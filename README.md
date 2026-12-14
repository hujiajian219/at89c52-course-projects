# AT89C52 单片机嵌入式课程设计项目集

基于 **AT89C52（Keil C51）+ Proteus 8** 完成的两个经典嵌入式课程设计项目，涵盖多通道 A/D 采集、实时时钟、单总线温度采集、译码扩展动态扫描及定时器中断调度。

## 项目列表

| 项目 | 核心器件 | 主要技术栈 | 详情 |
|---|---|---|---|
| **八路数字电压表** | AT89C52, ADC0808, 7SEG-MPX4-CA | 定时器 0 产生 10 kHz 时钟、ALE/START/EOC/OE 时序驱动、16 位溢出定位与定点四舍五入 | [查看项目](./adc0808-8ch-voltmeter/) |
| **多功能电子万年历** | AT89C52, DS1302, DS18B20, 5×74HC138 | 32 位数码管译码扫描（62.5 Hz）、三线串行/单总线时序、定时器 2 时基、4 键状态机与长按连调 | [查看项目](./ds1302-perpetual-calendar/) |

## 原理图预览

### 1. 基于 AT89C52 与 ADC0808 的八路数字电压表
![ADC0808 八路数字电压表原理图](./adc0808-8ch-voltmeter/docs/schematic.png)

### 2. 基于 AT89C52 与 DS1302 的万年历电子时钟
![AT89C52 万年历电子时钟原理图](./ds1302-perpetual-calendar/docs/schematic.png)

## 开发环境

- **MCU**：AT89C52（8051 内核）
- **固件开发**：Keil µVision（Keil C51）
- **电路仿真**：Proteus 8 Professional
