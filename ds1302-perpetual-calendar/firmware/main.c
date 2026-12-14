/********************************************************************
 * AT89C52 万年历电子时钟 (4×8位数码管 + 5×74HC138 + 蜂鸣器闹钟版)
 * 晶振: 11.0592MHz   Keil C51
 *
 * 4行同时显示:
 *   第1行 (0~7)  : 年月日         26-12-09
 *   第2行 (8~15) : 时分秒         20-33-40
 *   第3行 (16~23): 星期 + 闹钟    3  07-30.  (第1位1~7=周一~日, 末位小数点亮=闹钟开)
 *   第4行 (24~31): 温度           t  26.0C
 *
 * 按键说明:
 *   K1 (P3.2): 进入/切换设置 (年→月→日→时→分→秒→闹钟时→闹钟分→保存退出)
 *   K2 (P3.3): 正常=一键开关闹钟 / 设置中=保存退出
 *   K3 (P3.4): + (支持长按连加)
 *   K4 (P3.5): - (支持长按连减)
 *   闹钟响铃时按任意键停止
 ********************************************************************/
#include <reg52.h>
#include <intrins.h>

typedef unsigned char uchar;
typedef unsigned int  uint;
typedef unsigned long ulong;

#define SEG_PORT  P0

sbit DQ       = P1^0;     /* DS18B20 */
sbit SCLK     = P1^1;     /* DS1302 时钟 */
sbit DIO      = P1^2;     /* DS1302 数据 */
sbit CE       = P1^3;     /* DS1302 片选(RST) */

sbit KEY_SET  = P3^2;     /* K1: 设置 */
sbit KEY_MODE = P3^3;     /* K2: 闹钟开关 / 退出设置 */
sbit KEY_UP   = P3^4;     /* K3: + */
sbit KEY_DN   = P3^5;     /* K4: - */

uchar code seg_tab[10] = {0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
#define SEG_DASH   0x40   /* '-' */
#define SEG_BLANK  0x00   /* 空 */
#define SEG_T      0x78   /* 't' */
#define SEG_C      0x39   /* 'C' */
#define SEG_DP     0x80   /* 小数点 */

uchar code mdays[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
#define DAYS(y,m)  (((m)==2) ? ((((y)%4)==0) ? 29 : 28) : mdays[(m)-1])

/* DS1302 寄存器地址(写) */
#define REG_SEC    0x80
#define REG_MIN    0x82
#define REG_HOUR   0x84
#define REG_DATE   0x86
#define REG_MONTH  0x88
#define REG_WEEK   0x8A
#define REG_YEAR   0x8C
#define REG_WP     0x8E

/* ---------------- 全局变量 ---------------- */
uchar disp[32];
volatile uint tick = 0;            /* 0.5ms节拍, 2000个=1s */
volatile bit  sec_flag = 0;        /* 1s: 读温度 */
volatile bit  rd_flag  = 0;        /* 0.25s: 读DS1302 & 闪烁刷新 */
volatile bit  beep_on  = 0;        /* 蜂鸣器标志: 1响(P2.5=0), 0停(P2.5=1) */

uchar yy = 26, mo = 12, dd = 9;
uchar hh = 12, mm = 0,  ss = 0;

uchar al_hh = 7, al_mm = 30;       /* 默认闹钟 07:30 */
bit   al_on   = 1;                 /* 闹钟开关: 1开 0关 */
bit   al_ring = 0;                 /* 正在响铃标志 */

/* 0正常, 1年 2月 3日 4时 5分 6秒 7闹钟时 8闹钟分 */
uchar set_idx = 0;

uint  temp10   = 0;
bit   temp_neg = 0;
bit   temp_ok  = 0;
bit   ds_started = 0;

/* ---------------- 延时 ---------------- */
void delay_ms(uint n)
{
    uint j;
    while (n--)
        for (j = 0; j < 110; j++);
}

void delay_2us(uchar n)
{
    while (--n);
}

/* ================= DS1302 驱动 ================= */
void ds1302_write_byte(uchar dat)
{
    uchar i;
    for (i = 0; i < 8; i++)
    {
        DIO = (bit)(dat & 0x01);
        _nop_();
        SCLK = 1;
        _nop_(); _nop_();
        SCLK = 0;
        _nop_();
        dat >>= 1;
    }
}

uchar ds1302_read_byte(void)
{
    uchar i, dat = 0;
    DIO = 1;
    for (i = 0; i < 8; i++)
    {
        dat >>= 1;
        if (DIO) dat |= 0x80;
        SCLK = 1;
        _nop_(); _nop_();
        SCLK = 0;
        _nop_();
    }
    return dat;
}

void ds1302_write(uchar addr, uchar dat)
{
    CE = 0; SCLK = 0; _nop_(); _nop_();
    CE = 1; _nop_(); _nop_();
    ds1302_write_byte(addr);
    ds1302_write_byte(dat);
    CE = 0; _nop_(); _nop_();
}

uchar ds1302_read(uchar addr)
{
    uchar dat;
    CE = 0; SCLK = 0; _nop_(); _nop_();
    CE = 1; _nop_(); _nop_();
    ds1302_write_byte(addr | 0x01);
    dat = ds1302_read_byte();
    CE = 0; _nop_(); _nop_();
    return dat;
}

uchar bcd2dec(uchar b) { return (b >> 4) * 10 + (b & 0x0F); }
uchar dec2bcd(uchar d) { return ((d / 10) << 4) | (d % 10); }

/* 返回 1~7 (1=周一 ... 7=周日) */
uchar get_week(void)
{
    static uchar code t[12] = {0,3,2,5,0,3,5,1,4,6,2,4};
    uint y = 2000 + yy;
    uchar w;
    if (mo < 3) y--;
    w = (uchar)((y + y/4 - y/100 + y/400 + t[mo-1] + dd) % 7);
    return (w == 0) ? 7 : w;
}

void ds1302_write_all(void)
{
    ds1302_write(REG_WP,    0x00);
    ds1302_write(REG_SEC,   dec2bcd(ss));
    ds1302_write(REG_MIN,   dec2bcd(mm));
    ds1302_write(REG_HOUR,  dec2bcd(hh));
    ds1302_write(REG_DATE,  dec2bcd(dd));
    ds1302_write(REG_MONTH, dec2bcd(mo));
    ds1302_write(REG_WEEK,  get_week());
    ds1302_write(REG_YEAR,  dec2bcd(yy));
    ds1302_write(REG_WP,    0x80);
}

void ds1302_read_all(void)
{
    uchar s, m, h, d, mon, y;
    s   = bcd2dec(ds1302_read(REG_SEC)   & 0x7F);
    m   = bcd2dec(ds1302_read(REG_MIN)   & 0x7F);
    h   = bcd2dec(ds1302_read(REG_HOUR)  & 0x3F);
    d   = bcd2dec(ds1302_read(REG_DATE)  & 0x3F);
    mon = bcd2dec(ds1302_read(REG_MONTH) & 0x1F);
    y   = bcd2dec(ds1302_read(REG_YEAR));
    if (s < 60 && m < 60 && h < 24 && d >= 1 && d <= 31 && mon >= 1 && mon <= 12 && y <= 99)
    {
        ss = s; mm = m; hh = h; dd = d; mo = mon; yy = y;
    }
}

void ds1302_init(void)
{
    CE = 0; SCLK = 0; DIO = 1;
    if (ds1302_read(REG_SEC) & 0x80)
        ds1302_write_all();
    ds1302_read_all();
}

/* ================= DS18B20 驱动 ================= */
bit ds_reset(void)
{
    bit ok;
    EA = 0;
    DQ = 1;
    delay_2us(5);
    DQ = 0;
    delay_2us(250);
    DQ = 1;
    delay_2us(35);
    ok = !DQ;
    EA = 1;
    delay_2us(200);
    return ok;
}

void ds_write(uchar dat)
{
    uchar i;
    for (i = 0; i < 8; i++)
    {
        EA = 0;
        DQ = 0;
        _nop_(); _nop_();
        DQ = (bit)(dat & 0x01);
        delay_2us(28);
        DQ = 1;
        EA = 1;
        _nop_(); _nop_();
        dat >>= 1;
    }
}

uchar ds_read(void)
{
    uchar i, dat = 0;
    for (i = 0; i < 8; i++)
    {
        EA = 0;
        DQ = 0;
        _nop_(); _nop_();
        DQ = 1;
        _nop_(); _nop_(); _nop_();
        dat >>= 1;
        if (DQ) dat |= 0x80;
        delay_2us(25);
        EA = 1;
    }
    return dat;
}

void ds_start(void)
{
    if (ds_reset())
    {
        ds_write(0xCC);
        ds_write(0x44);
    }
}

void ds_get_temp(void)
{
    uchar lo, hi;
    uint  raw;

    if (!ds_reset()) { temp_ok = 0; return; }
    ds_write(0xCC);
    ds_write(0xBE);
    lo = ds_read();
    hi = ds_read();
    ds_reset();

    raw = ((uint)hi << 8) | lo;
    if (hi & 0xF8) { temp_neg = 1; raw = ~raw + 1; }
    else           temp_neg = 0;

    temp10 = (uint)(((ulong)raw * 10) >> 4);
    temp_ok = 1;
}

/* ================= 定时器2: 0.5ms 自动重装 (62.5Hz, 低CPU负载) ================= */
void timer2_init(void)
{
    T2CON  = 0x00;
    RCAP2H = 0xFE;           /* 65536 - 461 = 0xFE33 -> 0.5ms @11.0592MHz */
    RCAP2L = 0x33;
    TH2    = 0xFE;
    TL2    = 0x33;
    ET2    = 1;
    TR2    = 1;
}

void timer2_isr(void) interrupt 5
{
    static uchar pos = 0;
    static uint  rd_cnt = 0;

    TF2 = 0;

    SEG_PORT = 0x00;                                         /* 消影 */
    P2 = (beep_on ? 0xC0 : 0xE0) | (pos & 0x1F);             /* 直接写P2.5和P2.0~P2.4 */
    SEG_PORT = disp[pos];                                    /* 输出段码 */

    if (++pos >= 32) pos = 0;

    if (++rd_cnt >= 500)                     /* 0.25s */
    {
        rd_cnt = 0;
        rd_flag = 1;
    }
    if (++tick >= 2000)                      /* 1s */
    {
        tick = 0;
        sec_flag = 1;
    }
}

/* ================= 显示构建 (32位同步刷新) ================= */
void show2(uchar pos, uchar val, uchar blank)
{
    if (blank)
    {
        disp[pos]     = SEG_BLANK;
        disp[pos + 1] = SEG_BLANK;
    }
    else
    {
        disp[pos]     = seg_tab[val / 10];
        disp[pos + 1] = seg_tab[val % 10];
    }
}

void build_display(void)
{
    uchar off = (tick >= 1000);  /* 0.5s 闪烁节拍 */
    uchar i;

    /* 第1行 (0~7): 年月日 YY-MM-DD */
    show2(0, yy, (set_idx == 1) && off);
    disp[2] = SEG_DASH;
    show2(3, mo, (set_idx == 2) && off);
    disp[5] = SEG_DASH;
    show2(6, dd, (set_idx == 3) && off);

    /* 第2行 (8~15): 时分秒 HH-MM-SS */
    show2(8,  hh, (set_idx == 4) && off);
    disp[10] = SEG_DASH;
    show2(11, mm, (set_idx == 5) && off);
    disp[13] = SEG_DASH;
    show2(14, ss, (set_idx == 6) && off);

    /* 第3行 (16~23): 第1位星期(1~7) + 闹钟时分 (如 3  07-30.) */
    disp[16] = seg_tab[get_week()];
    disp[17] = SEG_BLANK;
    disp[18] = SEG_BLANK;

    if (al_ring && off)
    {
        for (i = 19; i < 24; i++) disp[i] = SEG_BLANK;
    }
    else
    {
        show2(19, al_hh, (set_idx == 7) && off);
        disp[21] = SEG_DASH;
        show2(22, al_mm, (set_idx == 8) && off);
        if (al_on) disp[23] |= SEG_DP;       /* 末位小数点亮=闹钟开 */
    }

    /* 第4行 (24~31): 温度 t  26.0C */
    disp[24] = SEG_T;
    disp[25] = SEG_BLANK;
    if (temp_ok)
    {
        disp[26] = temp_neg ? SEG_DASH : ((temp10 >= 1000) ? seg_tab[1] : SEG_BLANK);
        disp[27] = seg_tab[(temp10 / 100) % 10];
        disp[28] = seg_tab[(temp10 / 10) % 10] | SEG_DP;
        disp[29] = seg_tab[temp10 % 10];
    }
    else
    {
        disp[26] = SEG_BLANK;
        disp[27] = SEG_DASH;
        disp[28] = SEG_DASH | SEG_DP;
        disp[29] = SEG_DASH;
    }
    disp[30] = SEG_BLANK;
    disp[31] = SEG_C;

    /* 蜂鸣器控制 (响铃时0.5s滴滴响) */
    beep_on = (al_ring && !off);
}

/* ================= 按键 ================= */
uchar key_scan(void)
{
    if (!KEY_SET)  return 1;
    if (!KEY_MODE) return 2;
    if (!KEY_UP)   return 3;
    if (!KEY_DN)   return 4;
    return 0;
}

void adjust(uchar up)
{
    switch (set_idx)
    {
    case 1: yy = up ? ((yy >= 99) ? 0 : yy + 1) : ((yy == 0) ? 99 : yy - 1); break;
    case 2: mo = up ? ((mo >= 12) ? 1 : mo + 1) : ((mo <= 1) ? 12 : mo - 1); break;
    case 3:
        if (up) dd = (dd >= DAYS(yy, mo)) ? 1 : dd + 1;
        else    dd = (dd <= 1) ? DAYS(yy, mo) : dd - 1;
        break;
    case 4: hh = up ? ((hh >= 23) ? 0 : hh + 1) : ((hh == 0) ? 23 : hh - 1); break;
    case 5: mm = up ? ((mm >= 59) ? 0 : mm + 1) : ((mm == 0) ? 59 : mm - 1); break;
    case 6: ss = up ? ((ss >= 59) ? 0 : ss + 1) : ((ss == 0) ? 59 : ss - 1); break;
    case 7: al_hh = up ? ((al_hh >= 23) ? 0 : al_hh + 1) : ((al_hh == 0) ? 23 : al_hh - 1); break;
    case 8: al_mm = up ? ((al_mm >= 59) ? 0 : al_mm + 1) : ((al_mm == 0) ? 59 : al_mm - 1); break;
    default: return;
    }
    if (dd > DAYS(yy, mo)) dd = DAYS(yy, mo);
}

void exit_setting(void)
{
    set_idx = 0;
    ds1302_write_all();
}

void key_process(uchar k)
{
    /* 闹钟响铃时按任意键停止 */
    if (al_ring)
    {
        al_ring = 0;
        beep_on = 0;
        return;
    }

    switch (k)
    {
    case 1:                              /* K1 SET */
        if (set_idx == 0) set_idx = 1;
        else if (++set_idx > 8) exit_setting();
        break;
    case 2:                              /* K2 MODE */
        if (set_idx) exit_setting();
        else al_on = !al_on;             /* 正常状态一键开关闹钟 */
        break;
    case 3: if (set_idx) adjust(1); break;
    case 4: if (set_idx) adjust(0); break;
    }
}

/* ================= 主函数 ================= */
void main(void)
{
    uchar k;
    uint  cnt;

    SEG_PORT = 0x00;
    P2       = 0xE0;         /* 初始位选0, P2.5=1(蜂鸣器停) */
    beep_on  = 0;
    DQ       = 1;

    ds1302_init();
    build_display();
    timer2_init();
    EA = 1;

    ds_start();
    ds_started = 1;

    while (1)
    {
        /* ---- 按键 ---- */
        k = key_scan();
        if (k)
        {
            delay_ms(15);
            if (key_scan() == k)
            {
                key_process(k);
                build_display();
                cnt = 0;
                while (key_scan() == k)
                {
                    if (rd_flag)
                    {
                        rd_flag = 0;
                        build_display();
                    }
                    delay_ms(10);
                    if (set_idx && (k == 3 || k == 4))
                    {
                        cnt++;
                        if (cnt >= 40 && ((cnt - 40) % 10 == 0))
                        {
                            key_process(k);
                            build_display();
                        }
                    }
                }
            }
        }

        /* ---- 每0.25s读一次 DS1302 并刷新显示 ---- */
        if (rd_flag)
        {
            rd_flag = 0;
            if (set_idx == 0)
            {
                ds1302_read_all();
                /* 闹钟触发判断 */
                if (al_on && hh == al_hh && mm == al_mm && ss == 0)
                    al_ring = 1;
                if (al_ring && (hh != al_hh || mm != al_mm))
                    al_ring = 0;
            }
            build_display();
        }

        /* ---- 每秒读温度并启动下一次转换 ---- */
        if (sec_flag)
        {
            sec_flag = 0;
            if (ds_started) ds_get_temp();
            ds_start();
            ds_started = 1;
            build_display();
        }
    }
}