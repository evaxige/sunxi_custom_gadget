/*
 * USB Gadget基础管理程序
 * 
 * 职责：
 * - 初始化FunctionFS（写入USB描述符和字符串）
 * - 绑定到UDC
 * - 处理EP0事件（USB控制传输）
 * 
 * 不处理业务数据（ep1/ep2），业务数据由my_usb_client处理
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <endian.h>
#include <stdint.h>

#include <linux/usb/functionfs.h>

// 定义字节序转换宏
#ifndef cpu_to_le16
#if __BYTE_ORDER == __LITTLE_ENDIAN
#define cpu_to_le16(x) (x)
#define cpu_to_le32(x) (x)
#else
#define cpu_to_le16(x) __bswap_16(x)
#define cpu_to_le32(x) __bswap_32(x)
#endif
#endif

#define FFS_DIR "/dev/ffs"
#define EP0_PATH FFS_DIR "/ep0"

// 全局变量
static volatile int keep_running = 1;
static int ep0_fd = -1;

// USB 2.0描述符结构
struct descriptors_t {
    struct usb_functionfs_descs_head_v2 header;
    __le32 fs_count;
    __le32 hs_count;
    struct usb_interface_descriptor intf_fs;
    struct usb_endpoint_descriptor_no_audio ep_in_fs;
    struct usb_endpoint_descriptor_no_audio ep_out_fs;
    struct usb_interface_descriptor intf_hs;
    struct usb_endpoint_descriptor_no_audio ep_in_hs;
    struct usb_endpoint_descriptor_no_audio ep_out_hs;
} __attribute__((packed));

static struct descriptors_t descriptors = {
    .header = {
        .magic = FUNCTIONFS_DESCRIPTORS_MAGIC_V2,
        .length = sizeof(struct descriptors_t),
        .flags = FUNCTIONFS_HAS_FS_DESC | FUNCTIONFS_HAS_HS_DESC,
    },
    .fs_count = 3,
    .hs_count = 3,
    // Full Speed
    .intf_fs = {
        .bLength = sizeof(struct usb_interface_descriptor),
        .bDescriptorType = USB_DT_INTERFACE,
        .bInterfaceNumber = 0,
        .bNumEndpoints = 2,
        .bInterfaceClass = USB_CLASS_VENDOR_SPEC,
        .bInterfaceSubClass = 0,
        .bInterfaceProtocol = 0,
        .iInterface = 1,
    },
    .ep_in_fs = {
        .bLength = sizeof(struct usb_endpoint_descriptor_no_audio),
        .bDescriptorType = USB_DT_ENDPOINT,
        .bEndpointAddress = 1 | USB_DIR_IN,
        .bmAttributes = USB_ENDPOINT_XFER_BULK,
        .wMaxPacketSize = 64,
    },
    .ep_out_fs = {
        .bLength = sizeof(struct usb_endpoint_descriptor_no_audio),
        .bDescriptorType = USB_DT_ENDPOINT,
        .bEndpointAddress = 1 | USB_DIR_OUT,
        .bmAttributes = USB_ENDPOINT_XFER_BULK,
        .wMaxPacketSize = 64,
    },
    // High Speed
    .intf_hs = {
        .bLength = sizeof(struct usb_interface_descriptor),
        .bDescriptorType = USB_DT_INTERFACE,
        .bInterfaceNumber = 0,
        .bNumEndpoints = 2,
        .bInterfaceClass = USB_CLASS_VENDOR_SPEC,
        .bInterfaceSubClass = 0,
        .bInterfaceProtocol = 0,
        .iInterface = 1,
    },
    .ep_in_hs = {
        .bLength = sizeof(struct usb_endpoint_descriptor_no_audio),
        .bDescriptorType = USB_DT_ENDPOINT,
        .bEndpointAddress = 1 | USB_DIR_IN,
        .bmAttributes = USB_ENDPOINT_XFER_BULK,
        .wMaxPacketSize = 512,
    },
    .ep_out_hs = {
        .bLength = sizeof(struct usb_endpoint_descriptor_no_audio),
        .bDescriptorType = USB_DT_ENDPOINT,
        .bEndpointAddress = 1 | USB_DIR_OUT,
        .bmAttributes = USB_ENDPOINT_XFER_BULK,
        .wMaxPacketSize = 512,
    },
};

// USB字符串描述符
#define STR_INTERFACE "USB Interface"

static const struct {
    struct usb_functionfs_strings_head header;
    __le16 code;
    const char str1[sizeof(STR_INTERFACE)];
} __attribute__((packed)) strings = {
    .header = {
        .magic = FUNCTIONFS_STRINGS_MAGIC,
        .length = sizeof(strings),
        .str_count = 1,
        .lang_count = 1,
    },
    .code = 0x0409, // en-US
    .str1 = STR_INTERFACE,
};

// 解绑UDC函数
void unbind_udc(void) {
    FILE *fp = fopen("/sys/kernel/config/usb_gadget/my_usb/UDC", "w");
    if (fp) {
        fwrite("\n", 1, 1, fp);
        fclose(fp);
    }
}

// 信号处理
void signal_handler(int signum) {
    printf("\n收到信号 %d, 正在退出...\n", signum);
    keep_running = 0;
    unbind_udc();
    printf("已解绑UDC\n");
}

// 找到UDC设备名称
char* find_udc_device(void) {
    DIR *dir;
    struct dirent *entry;
    char *udc_name = NULL;
    
    dir = opendir("/sys/class/udc");
    if (!dir) {
        perror("无法打开 /sys/class/udc");
        return NULL;
    }
    
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] != '.') {
            udc_name = strdup(entry->d_name);
            break;
        }
    }
    
    closedir(dir);
    return udc_name;
}

// 绑定到UDC
int bind_to_udc(void) {
    char *udc_name = find_udc_device();
    if (!udc_name) {
        fprintf(stderr, "未找到UDC设备\n");
        return -1;
    }
    
    printf("找到UDC设备: %s\n", udc_name);
    
    FILE *fp = fopen("/sys/kernel/config/usb_gadget/my_usb/UDC", "w");
    if (!fp) {
        perror("无法打开UDC文件");
        free(udc_name);
        return -1;
    }
    
    fprintf(fp, "%s\n", udc_name);
    fclose(fp);
    free(udc_name);
    
    printf("已绑定到UDC\n");
    return 0;
}

// 初始化FunctionFS
int init_functionfs(void) {
    int ret;
    
    // 打开ep0
    printf("打开 %s...\n", EP0_PATH);
    ep0_fd = open(EP0_PATH, O_RDWR);
    if (ep0_fd < 0) {
        perror("无法打开ep0");
        return -1;
    }
    
    // 写入描述符
    printf("写入USB描述符...\n");
    ret = write(ep0_fd, &descriptors, sizeof(descriptors));
    if (ret < 0) {
        perror("写入描述符失败");
        close(ep0_fd);
        return -1;
    }
    printf("已写入 %d 字节描述符\n", ret);
    
    // 写入字符串
    printf("写入USB字符串...\n");
    ret = write(ep0_fd, &strings, sizeof(strings));
    if (ret < 0) {
        perror("写入字符串失败");
        close(ep0_fd);
        return -1;
    }
    printf("已写入 %d 字节字符串\n", ret);
    
    printf("FunctionFS初始化成功\n");
    return 0;
}

// 处理EP0事件（USB控制传输）
void* ep0_thread(void *arg) {
    struct usb_functionfs_event event;
    int ret;
    
    printf("EP0事件处理线程已启动\n");
    
    while (keep_running) {
        ret = read(ep0_fd, &event, sizeof(event));
        if (ret < 0) {
            if (errno == EINTR || !keep_running) {
                break;
            }
            perror("读取EP0事件失败");
            continue;
        }
        
        if (ret < sizeof(event)) {
            fprintf(stderr, "读取的事件数据不完整\n");
            continue;
        }
        
        switch (event.type) {
            case FUNCTIONFS_BIND:
                printf("USB事件: BIND\n");
                break;
                
            case FUNCTIONFS_UNBIND:
                printf("USB事件: UNBIND\n");
                break;
                
            case FUNCTIONFS_ENABLE:
                printf("USB事件: ENABLE (主机已连接)\n");
                break;
                
            case FUNCTIONFS_DISABLE:
                printf("USB事件: DISABLE (主机已断开)\n");
                break;
                
            case FUNCTIONFS_SETUP:
                // SETUP请求可以在这里处理，也可以简单忽略
                if (event.u.setup.bRequestType & USB_DIR_IN) {
                    uint8_t response[256] = {0};
                    int len = (event.u.setup.wLength > sizeof(response)) ? 
                              sizeof(response) : event.u.setup.wLength;
                    ret = write(ep0_fd, response, len);
                    (void)ret; // 忽略返回值
                } else {
                    if (event.u.setup.wLength > 0) {
                        uint8_t buffer[256];
                        int len = (event.u.setup.wLength > sizeof(buffer)) ? 
                                  sizeof(buffer) : event.u.setup.wLength;
                        ret = read(ep0_fd, buffer, len);
                        (void)ret; // 忽略返回值
                    }
                }
                break;
                
            case FUNCTIONFS_SUSPEND:
                printf("USB事件: SUSPEND\n");
                break;
                
            case FUNCTIONFS_RESUME:
                printf("USB事件: RESUME\n");
                break;
                
            default:
                break;
        }
    }
    
    printf("EP0事件处理线程已退出\n");
    return NULL;
}

int main(int argc, char *argv[]) {
    pthread_t ep0_tid;
    int ret;
    
    printf("========================================\n");
    printf("  my_usb Gadget 基础管理程序\n");
    printf("  VID:PID = 2288:0032\n");
    printf("========================================\n\n");
    
    // 设置信号处理
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    // 初始化FunctionFS
    printf("正在初始化FunctionFS...\n");
    if (init_functionfs() < 0) {
        fprintf(stderr, "FunctionFS初始化失败\n");
        return 1;
    }
    
    // 绑定到UDC
    printf("\n正在绑定到UDC...\n");
    if (bind_to_udc() < 0) {
        fprintf(stderr, "绑定到UDC失败\n");
        close(ep0_fd);
        return 1;
    }
    
    // 创建EP0事件处理线程
    printf("\n启动EP0事件处理线程...\n");
    ret = pthread_create(&ep0_tid, NULL, ep0_thread, NULL);
    if (ret != 0) {
        fprintf(stderr, "创建EP0线程失败: %s\n", strerror(ret));
        unbind_udc();
        close(ep0_fd);
        return 1;
    }
    
    printf("\n========================================\n");
    printf("USB Gadget基础管理程序已启动\n");
    printf("现在可以启动业务程序 (my_usb_client) 进行数据读写\n");
    printf("按Ctrl+C退出程序\n");
    printf("========================================\n\n");
    
    // 等待线程结束
    pthread_join(ep0_tid, NULL);
    
    // 清理
    printf("\n正在清理资源...\n");
    unbind_udc();
    printf("UDC已解绑\n");
    
    if (ep0_fd >= 0) {
        close(ep0_fd);
    }
    
    printf("程序已退出\n");
    return 0;
}

