# sunxi_custom_gadget
Develop custom USB devices using USB Gadget on Allwinner H616/H618 platforms

Due to certain reasons, when using development boards with Allwinner’s H616/H618 series, such as Orange Pi Zero2/2w/3, it is impossible to create custom USB devices in sysfs when using the gadget driver;
it is necessary to write a program to set USB-related parameters and bind the UDC during the binding process.
The solution was obtained with the assistance of Cursor analysis.

由于某种原因采用全志的H616/H618系列的开发版，比如Orange Pi Zero2/2w/3等, 使用gadget驱动的时候无法在sysfs中创建自定义的usb设备;
需要在绑定UDC的时候使用编写程序进行USB相关参数的写入和绑定UDC。

解决方案是有Cursor辅助分析得到的。

Usage:  
./setup_gadget.sh  
./my_usb_gadget
