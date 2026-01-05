#!/bin/bash
# my_usb Gadget配置脚本
# 创建一个使用FunctionFS的自定义USB设备

set -e

GADGET_NAME="my_usb"
CONFIGFS_HOME="/sys/kernel/config/usb_gadget"
GADGET_DIR="${CONFIGFS_HOME}/${GADGET_NAME}"
FFS_DIR="/dev/ffs"

# 获取eth0的MAC地址作为序列号
get_serial_number() {
    local mac=$(cat /sys/class/net/eth0/address 2>/dev/null || echo "00:00:00:00:00:00")
    # 转换为小写并去掉冒号
    echo "${mac}" | tr '[:upper:]' '[:lower:]' | tr -d ':'
}

SERIAL_NUMBER=$(get_serial_number)

echo "正在配置USB Gadget设备..."
echo "序列号: ${SERIAL_NUMBER}"

# 1. 加载必要的内核模块
echo "加载内核模块..."
modprobe libcomposite
modprobe usb_f_fs

# 2. 挂载configfs（如果未挂载）
if ! mount | grep -q configfs; then
    mount -t configfs none /sys/kernel/config
fi

# 3. 创建FunctionFS挂载点
echo "创建FunctionFS挂载点..."
mkdir -p "${FFS_DIR}"

# 4. 如果gadget已存在，先清理
if [ -d "${GADGET_DIR}" ]; then
    echo "清理已存在的gadget配置..."
    
    # 尝试断开UDC连接
    if [ -f "${GADGET_DIR}/UDC" ]; then
        echo "" > "${GADGET_DIR}/UDC" 2>/dev/null || true
    fi
    
    # 卸载FunctionFS
    umount "${FFS_DIR}" 2>/dev/null || true
    
    # 删除符号链接
    rm -f "${GADGET_DIR}/configs/c.1/ffs.my_usb" 2>/dev/null || true
    
    # 删除functions
    rmdir "${GADGET_DIR}/functions/ffs.my_usb" 2>/dev/null || true
    
    # 删除配置
    rmdir "${GADGET_DIR}/configs/c.1/strings/0x409" 2>/dev/null || true
    rmdir "${GADGET_DIR}/configs/c.1" 2>/dev/null || true
    
    # 删除字符串
    rmdir "${GADGET_DIR}/strings/0x409" 2>/dev/null || true
    
    # 删除gadget目录
    rmdir "${GADGET_DIR}" 2>/dev/null || true
    
    sleep 1
fi

# 5. 创建gadget
echo "创建gadget设备..."
mkdir -p "${GADGET_DIR}"
cd "${GADGET_DIR}"

# 6. 设置USB设备描述符
echo "配置设备描述符..."
echo 0x1177 > idVendor          # VID
echo 0x0064 > idProduct         # PID
echo 0x0200 > bcdUSB            # USB 2.0
echo 0x0100 > bcdDevice         # 设备版本 1.0

echo 0x00 > bDeviceClass        # 在接口中定义
echo 0x00 > bDeviceSubClass
echo 0x00 > bDeviceProtocol

# 7. 设置设备字符串（英语）
echo "配置设备字符串..."
mkdir -p strings/0x409
echo "User" > strings/0x409/manufacturer
echo "MyUSB" > strings/0x409/product
echo "${SERIAL_NUMBER}" > strings/0x409/serialnumber

# 8. 创建配置
echo "创建USB配置..."
mkdir -p configs/c.1
mkdir -p configs/c.1/strings/0x409
echo "FFS Configuration" > configs/c.1/strings/0x409/configuration
echo 250 > configs/c.1/MaxPower  # 500mA

# 9. 创建FunctionFS function
echo "创建FunctionFS function..."
mkdir -p functions/ffs.emrtd

# 10. 挂载FunctionFS到指定目录
echo "挂载FunctionFS..."
mount -t functionfs emrtd "${FFS_DIR}"

# 11. 链接function到配置
echo "链接function到配置..."
ln -s functions/ffs.emrtd configs/c.1/

echo "USB Gadget配置完成，等待用户态程序启动..."
echo "FunctionFS挂载点: ${FFS_DIR}"
echo "在启动用户态程序后，需要将UDC绑定到gadget"
echo "UDC绑定将由用户态程序完成"

exit 0

