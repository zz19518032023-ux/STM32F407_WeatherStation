
#include "esp32.h"
#include "usart2.h"
#include "cpu_tick.h"
#include <string.h>
#include "rtc.h"
#include <stdio.h>
static char esp32_response[ESP32_RESPONSE_SIZE];

static ESP32_DataTypeDef esp32_data;

/*
 * 等待 AT 响应时每毫秒回调一次，让上层扫描按键、刷新界面。
 * main.c 里定义了同名强符号，链接时覆盖这里；没有上层实现也不会报错。
 */
__weak void App_BlockingHook(void)
{
}

/* 目标时区：东八区 */
#define ESP32_TARGET_TIMEZONE   8

/*
 * 模块实际生效的时区（小时），由 AT+CIPSNTPCFG? 回读得到。
 * 有的模块会忽略/沿用出厂或上一次的时区配置（例如 6），
 * 此时 CIPSNTPTIME? 返回的时间会整体偏 2 小时。
 * 回读后与目标时区比较，差额在 STM32 侧补齐，保证显示时间正确。
 */
static int8_t  esp32_timezone = ESP32_TARGET_TIMEZONE;
static uint8_t esp32_timezone_valid = 0;


/* 内部函数：清空串口接收缓冲区 */
static void ESP32_ClearRxBuffer(void)
{
    uint8_t data;

    while(USART2_ReadByte(&data))
    {
    }
}


/* 内部函数：提取指定字段的引号内容 */
static uint8_t ESP32_GetQuotedValue(const char *response, const char *key, char *dest, uint16_t dest_size)
{
    const char *p;
    const char *start;
    uint16_t i = 0;

    if(response == 0 || key == 0 || dest == 0 || dest_size == 0)
    {
        return 0;
    }

    dest[0] = '\0';

    p = strstr(response, key);

    if(p == 0)
    {
        return 0;
    }

    p = strchr(p, '"');

    if(p == 0)
    {
        return 0;
    }

    start = p + 1;
    p = strchr(start, '"');

    if(p == 0)
    {
        return 0;
    }

    while(start + i < p && i < dest_size - 1)
    {
        dest[i] = start[i];
        i++;
    }

    dest[i] = '\0';

    return 1;
}


/* 内部函数：提取NTP时间 */
static uint8_t ESP32_GetTimeValue(const char *response, char *dest, uint16_t dest_size)
{
    const char *p;
    uint16_t i = 0;

    if(response == 0 || dest == 0 || dest_size == 0)
    {
        return 0;
    }

    dest[0] = '\0';

    p = strstr(response, "+CIPSNTPTIME:");

    if(p == 0)
    {
        return 0;
    }

    p += strlen("+CIPSNTPTIME:");

    while(*p == ' ')
    {
        p++;
    }

    while(*p != '\0' && *p != '\r' && *p != '\n' && i < dest_size - 1)
    {
        dest[i++] = *p++;
    }

    dest[i] = '\0';

    return (i > 0);
}


/* ESP32初始化 */
void ESP32_Init(uint32_t baudrate)
{
    memset(&esp32_data, 0, sizeof(esp32_data));
    memset(esp32_response, 0, sizeof(esp32_response));

    USART2_Init(baudrate);
}


/* 发送AT指令并等待响应 */
ESP32_Result ESP32_SendCommand(const char *command, uint32_t timeout_ms)
{
    uint32_t elapsed = 0;
    uint16_t length = 0;
    uint8_t data;
    uint32_t overflow_before;

    if(command == 0)
    {
        return ESP32_RESULT_INVALID;
    }

    memset(esp32_response, 0, sizeof(esp32_response));

    ESP32_ClearRxBuffer();

    overflow_before = USART2_GetRxOverflowCount();

    USART2_SendString(command);
    USART2_SendString("\r\n");

    while(elapsed < timeout_ms)
    {
        while(USART2_ReadByte(&data))
        {
            if(length < ESP32_RESPONSE_SIZE - 1)
            {
                esp32_response[length++] = (char)data;
                esp32_response[length] = '\0';
            }
            else
            {
                return ESP32_RESULT_OVERFLOW;
            }

            /* 判断指令执行成功 */
            if(strstr(esp32_response, "\r\nOK\r\n") != 0 || strstr(esp32_response, "\nOK\r\n") != 0)
            {
                if(USART2_GetRxOverflowCount() != overflow_before)
                {
                    return ESP32_RESULT_OVERFLOW;
                }

                return ESP32_RESULT_OK;
            }

            /* 判断指令执行失败 */
            if(strstr(esp32_response, "\r\nERROR\r\n") != 0 || strstr(esp32_response, "\nERROR\r\n") != 0)
            {
                return ESP32_RESULT_ERROR;
            }
        }

        cpu_delay_ms(1);

        /* 等待 AT 响应期间扫描按键、刷新界面（main.c 里覆盖实现） */
        App_BlockingHook();

        elapsed++;
    }

    if(USART2_GetRxOverflowCount() != overflow_before)
    {
        return ESP32_RESULT_OVERFLOW;
    }

    return ESP32_RESULT_TIMEOUT;
}


/* 获取最近一次AT指令响应 */
const char *ESP32_GetLastResponse(void)
{
    return esp32_response;
}


/* ESP32功能诊断 */
void ESP32_RunDiagnostics(void)
{
    ESP32_Result result;

    /* 1. AT基础通信 */
    result = ESP32_SendCommand("AT", 2000);
    esp32_data.at_ready = (result == ESP32_RESULT_OK);

    /* 2. 查询固件版本 */
    result = ESP32_SendCommand("AT+GMR", 3000);
    esp32_data.firmware_query_ok = (result == ESP32_RESULT_OK);

    /* 3. 查询Wi-Fi连接状态 */
    result = ESP32_SendCommand("AT+CWSTATE?", 3000);

    esp32_data.wifi_state_query_ok = 0;
    esp32_data.wifi_connected = 0;

    if(result == ESP32_RESULT_OK && strstr(esp32_response, "+CWSTATE:") != 0)
    {
        esp32_data.wifi_state_query_ok = 1;

        if(strstr(esp32_response, "+CWSTATE:2") != 0)
        {
            esp32_data.wifi_connected = 1;
            ESP32_GetQuotedValue(esp32_response, "+CWSTATE:", esp32_data.wifi_ssid, sizeof(esp32_data.wifi_ssid));
        }
    }

    /* 4. 查询Wi-Fi信息 */
    result = ESP32_SendCommand("AT+CWJAP?", 3000);

    esp32_data.wifi_info_query_ok = 0;

    if(result == ESP32_RESULT_OK && strstr(esp32_response, "+CWJAP:") != 0)
    {
        esp32_data.wifi_info_query_ok = 1;
        ESP32_GetQuotedValue(esp32_response, "+CWJAP:", esp32_data.wifi_ssid, sizeof(esp32_data.wifi_ssid));
    }

    /* 5. 查询IP地址 */
    result = ESP32_SendCommand("AT+CIPSTA?", 3000);

    esp32_data.ip_query_ok = 0;

    if(result == ESP32_RESULT_OK && strstr(esp32_response, "+CIPSTA:ip:") != 0)
    {
        esp32_data.ip_query_ok = 1;

        ESP32_GetQuotedValue(esp32_response, "+CIPSTA:ip:", esp32_data.ip_address, sizeof(esp32_data.ip_address));
        ESP32_GetQuotedValue(esp32_response, "+CIPSTA:gateway:", esp32_data.gateway, sizeof(esp32_data.gateway));
        ESP32_GetQuotedValue(esp32_response, "+CIPSTA:netmask:", esp32_data.netmask, sizeof(esp32_data.netmask));
    }

    /* 6. 查询NTP配置 */
    result = ESP32_SendCommand("AT+CIPSNTPCFG?", 3000);

    esp32_data.ntp_config_query_ok = (result == ESP32_RESULT_OK && strstr(esp32_response, "+CIPSNTPCFG:") != 0);

    /* 7. 查询NTP时间 */
    result = ESP32_SendCommand("AT+CIPSNTPTIME?", 3000);

    esp32_data.ntp_time_query_ok = 0;

    if(result == ESP32_RESULT_OK)
    {
        esp32_data.ntp_time_query_ok = ESP32_GetTimeValue(esp32_response, esp32_data.ntp_time, sizeof(esp32_data.ntp_time));
    }

    /* 8. 记录串口接收溢出次数 */
    esp32_data.rx_overflow_count = USART2_GetRxOverflowCount();
}


/* 获取ESP32数据结构体 */
ESP32_DataTypeDef *ESP32_GetData(void)
{
    return &esp32_data;
}

/*
 * 设置SNTP参数：时区 8（东八区），服务器用国内可达性较好的两台。
 * 若模块被重新烧录或更换，CIPSNTPTIME? 只会返回 UTC，
 * 导致整机时间相差 8 小时；这里在上电握手时显式下发一次配置。
 *
 * 下发后再用 AT+CIPSNTPCFG? 回读实际生效的时区：
 * 有些模块（或旧固件）并不接受这次设置，仍然沿用之前的时区，
 * 回读值才是真正决定 CIPSNTPTIME? 结果的那个时区。
 */
uint8_t ESP32_ConfigNTP(void)
{
    const char *p;
    int enable;
    int timezone;

    esp32_timezone_valid = 0;

    esp32_data.ntp_config_query_ok =
        (ESP32_SendCommand("AT+CIPSNTPCFG=1,8,\"cn.ntp.org.cn\",\"ntp.sjtu.edu.cn\"", 3000) == ESP32_RESULT_OK);

    if(ESP32_SendCommand("AT+CIPSNTPCFG?", 2000) == ESP32_RESULT_OK)
    {
        p = strstr(esp32_response, "+CIPSNTPCFG:");

        if(p != 0)
        {
            p += strlen("+CIPSNTPCFG:");

            enable = 0;
            timezone = 0;

            if(sscanf(p,"%d,%d",&enable,&timezone) == 2)
            {
                /* 只接受整数小时格式（-12 ~ 14）；若模块返回 0800 这类
                   UTC 偏移格式，这里解析不出两个整数，保留未知状态 */
                if(timezone >= -12 && timezone <= 14)
                {
                    esp32_timezone = (int8_t)timezone;
                    esp32_timezone_valid = 1;
                }
            }
        }
    }

    esp32_data.ntp_timezone = esp32_timezone;

    return esp32_data.ntp_config_query_ok;
}

/* 将英文月份缩写转换为 RTC 月份 */
static uint8_t ESP32_ParseMonth(const char *month)
{
    if(strcmp(month, "Jan") == 0) return 1;
    if(strcmp(month, "Feb") == 0) return 2;
    if(strcmp(month, "Mar") == 0) return 3;
    if(strcmp(month, "Apr") == 0) return 4;
    if(strcmp(month, "May") == 0) return 5;
    if(strcmp(month, "Jun") == 0) return 6;
    if(strcmp(month, "Jul") == 0) return 7;
    if(strcmp(month, "Aug") == 0) return 8;
    if(strcmp(month, "Sep") == 0) return 9;
    if(strcmp(month, "Oct") == 0) return 10;
    if(strcmp(month, "Nov") == 0) return 11;
    if(strcmp(month, "Dec") == 0) return 12;

    return 0;
}
/* 将英文星期缩写转换为 RTC 星期 */
static uint8_t ESP32_ParseWeekday(const char *weekday)
{
    if(strcmp(weekday, "Mon") == 0) return RTC_Weekday_Monday;
    if(strcmp(weekday, "Tue") == 0) return RTC_Weekday_Tuesday;
    if(strcmp(weekday, "Wed") == 0) return RTC_Weekday_Wednesday;
    if(strcmp(weekday, "Thu") == 0) return RTC_Weekday_Thursday;
    if(strcmp(weekday, "Fri") == 0) return RTC_Weekday_Friday;
    if(strcmp(weekday, "Sat") == 0) return RTC_Weekday_Saturday;
    if(strcmp(weekday, "Sun") == 0) return RTC_Weekday_Sunday;

    return 0;
}

/* 判断公历闰年 */
static uint8_t ESP32_IsLeapYear(uint16_t year)
{
    if((year % 4) != 0)
    {
        return 0;
    }

    if((year % 100) != 0)
    {
        return 1;
    }

    return (uint8_t)((year % 400) == 0);
}

/* 公历日期 -> 自 2000-01-01 起的天数 */
static uint32_t ESP32_DateToDays(uint16_t year, uint8_t month, uint8_t day)
{
    static const uint8_t month_days[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    uint32_t days = 0;
    uint16_t y;
    uint8_t m;

    for(y = 2000; y < year; y++)
    {
        days += ESP32_IsLeapYear(y) ? 366u : 365u;
    }

    for(m = 1; m < month; m++)
    {
        days += month_days[m - 1];

        if(m == 2 && ESP32_IsLeapYear(year))
        {
            days += 1;
        }
    }

    return days + (uint32_t)(day - 1);
}

/* 自 2000-01-01 起的天数 -> 公历日期 */
static void ESP32_DaysToDate(uint32_t days, uint16_t *year, uint8_t *month, uint8_t *day)
{
    static const uint8_t month_days[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    uint16_t y = 2000;
    uint8_t m = 1;
    uint16_t year_len;
    uint8_t month_len;

    while(1)
    {
        year_len = ESP32_IsLeapYear(y) ? 366u : 365u;

        if(days < year_len)
        {
            break;
        }

        days -= year_len;
        y++;
    }

    while(1)
    {
        month_len = month_days[m - 1];

        if(m == 2 && ESP32_IsLeapYear(y))
        {
            month_len = 29;
        }

        if(days < month_len)
        {
            break;
        }

        days -= month_len;
        m++;
    }

    *year = y;
    *month = m;
    *day = (uint8_t)(days + 1);
}

/*
 * 按整小时平移日期时间（时区补偿用）。
 * 会正确处理跨天、跨月、跨年和闰年，并重新计算星期。
 */
static void ESP32_ShiftDateTime(RTC_DateTypeDef *date, RTC_TimeTypeDef *time, int8_t hours)
{
    int32_t second_of_day;
    uint32_t days;
    uint16_t year;
    uint8_t month;
    uint8_t day;

    if(date == 0 || time == 0 || hours == 0)
    {
        return;
    }

    second_of_day = (int32_t)time->RTC_Hours * 3600
                  + (int32_t)time->RTC_Minutes * 60
                  + (int32_t)time->RTC_Seconds;

    second_of_day += (int32_t)hours * 3600;

    year = (uint16_t)(2000 + date->RTC_Year);
    month = date->RTC_Month;
    day = date->RTC_Date;

    days = ESP32_DateToDays(year, month, day);

    while(second_of_day < 0)
    {
        second_of_day += 86400;
        days--;
    }

    while(second_of_day >= 86400)
    {
        second_of_day -= 86400;
        days++;
    }

    ESP32_DaysToDate(days, &year, &month, &day);

    time->RTC_Hours = (uint8_t)(second_of_day / 3600);
    time->RTC_Minutes = (uint8_t)((second_of_day % 3600) / 60);
    time->RTC_Seconds = (uint8_t)(second_of_day % 60);

    date->RTC_Year = (uint8_t)(year - 2000);
    date->RTC_Month = month;
    date->RTC_Date = day;

    /* 2000-01-01 是星期六（SPL 中为 6），据此重算星期 */
    date->RTC_WeekDay = (uint8_t)(((days + 5u) % 7u) + 1u);
}

uint8_t ESP32_GetNetworkTime(RTC_TimeTypeDef *time,RTC_DateTypeDef *date)
{
	char weekday[4];
	char month[4];
	int day;
	int hour;
	int minute;
	int second;
	int year;
	
	uint8_t month_num;
	uint8_t weekday_num;
	
	RTC_TimeTypeDef parsed_time;
	RTC_DateTypeDef parsed_date;
	
	if(time == 0 || date == 0)
	{
		return 0;
	}
	if(ESP32_SendCommand("AT+CIPSNTPTIME?",3000) != ESP32_RESULT_OK)
	{
		esp32_data.ntp_time_query_ok = 0;
		return 0;
	}
	if(!ESP32_GetTimeValue(esp32_response,esp32_data.ntp_time,sizeof(esp32_data.ntp_time)))
	{
		esp32_data.ntp_time_query_ok = 0;
		return 0;
	}
	if(sscanf(esp32_data.ntp_time,"%3s %3s %d %d:%d:%d %d",weekday,month,&day,&hour,&minute,&second,&year) != 7)
	{
		esp32_data.ntp_time_query_ok = 0;
		return 0;
	}
	weekday_num = ESP32_ParseWeekday(weekday);
	month_num = ESP32_ParseMonth(month);
	
	memset(&parsed_time,0,sizeof(parsed_time));
	memset(&parsed_date,0,sizeof(parsed_date));
	
	parsed_time.RTC_Hours = hour;
	parsed_time.RTC_Minutes = minute;
	parsed_time.RTC_Seconds = second;
	
	parsed_date.RTC_Year = year - 2000;
	parsed_date.RTC_Month = month_num;
	parsed_date.RTC_Date = day;
	parsed_date.RTC_WeekDay = weekday_num;
	if(weekday_num == 0 ||
	   month_num == 0 ||
	   year < 2000 || year > 2099 ||
	   day < 1 || day > 31 ||
	   hour < 0 || hour > 23 ||
	   minute < 0 || minute > 59 ||
	   second < 0 || second > 59)
	{
		esp32_data.ntp_time_query_ok = 0;
		return 0;
	}
	/*
	 * 模块实际时区若不是东八区，在这里补齐差额。
	 * 例：模块被残留配置成 UTC+6，CIPSNTPTIME? 会返回早 2 小时的时间，
	 * 补偿 (8-6)=2 小时后才是本地时间。
	 */
	if(esp32_timezone_valid && esp32_timezone != ESP32_TARGET_TIMEZONE)
	{
		ESP32_ShiftDateTime(&parsed_date,
		                    &parsed_time,
		                    (int8_t)(ESP32_TARGET_TIMEZONE - esp32_timezone));
	}

	*time = parsed_time;
	*date = parsed_date;
	
	esp32_data.ntp_time_query_ok = 1;
	return 1;	
}
uint8_t ESP32_ConfigWiFiReconnect(void)
{
	int reconn_interval;
	int reconn_repeat;
	const char *p;

	if(ESP32_SendCommand("AT+SYSSTORE=1",2000) != ESP32_RESULT_OK)
	{
		return 0;
	}
	if(ESP32_SendCommand("AT+CWRECONNCFG=10,0",2000) != ESP32_RESULT_OK)
	{
		return 0;
	}
	if(ESP32_SendCommand("AT+CWRECONNCFG?",2000) != ESP32_RESULT_OK)
	{
		return 0;
	}

	/*
	 * 原来的写法把 tag 拼成了 "+CWRECO8NNCFG:"，
	 * strstr 必然返回 NULL，再接 sizeof 偏移和 sscanf，
	 * 一旦调用就是 HardFault。这里按标准格式 +CWRECONNCFG:<interval>,<repeat> 解析。
	 */
	p = strstr(esp32_response,"+CWRECONNCFG:");
	if(p == 0)
	{
		return 0;
	}

	p += strlen("+CWRECONNCFG:");

	if(sscanf(p,"%d,%d",&reconn_interval,&reconn_repeat) != 2)
	{
		return 0;
	}

	return (reconn_interval == 10 && reconn_repeat == 0);
}
uint8_t ESP32_CheckWiFi(void)
{
	ESP32_Result result;
	int state = -1;
	result = ESP32_SendCommand("AT+CWSTATE?",2000);
	esp32_data.wifi_state_query_ok = 0;
	esp32_data.wifi_connected = 0;
	if(result != ESP32_RESULT_OK)
	{
		return 0;
	}
	if(strstr(esp32_response,"+CWSTATE:") == 0)
	{
		return 0;
	}
	if(sscanf(strstr(esp32_response, "+CWSTATE:") + strlen("+CWSTATE:"), "%d", &state) != 1)
	{
		return 0;
	}
	esp32_data.wifi_state_query_ok = 1;
	if(state == 2)
	{
		esp32_data.wifi_connected = 1;
		ESP32_GetQuotedValue(esp32_response, "+CWSTATE:", esp32_data.wifi_ssid, sizeof(esp32_data.wifi_ssid));
		return 1;
	}
	return 0;
}


