#ifndef __HTTP_WATCH_H
#define __HTTP_WATCH_H

#include <stdint.h>

#define WIFI_SSID     "NotePro"
#define WIFI_PASSWORD "88888888"

#define SNTP_SERVER1  "pool.ntp.org"
#define SNTP_SERVER2  "time.nist.gov"
#define SNTP_SERVER3  "ntp.aliyun.com"

#define TIMEZONE      "CST-8"

void http_watch_init(void);
void http_set_alert_callback(void (*cb)(void));

#endif
