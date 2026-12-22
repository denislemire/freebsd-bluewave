// SPDX-License-Identifier: BSD-2-Clause
#include <bluetooth.h>
#include <err.h>
#include <errno.h>
#include <glib.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *reply(const char *line, int *level)
{
    unsigned value;
    char extra;
    if (strncmp(line, "AT+BRSF=", 8) == 0)
        return "+BRSF: 1024\r\n\r\nOK";
    if (!strcmp(line, "AT+CIND=?"))
        return "+CIND: \"service\",(0,1),\"call\",(0,1),\"callsetup\",(0-3),"
               "\"callheld\",(0-2),\"signal\",(0-5),\"roam\",(0,1),\"battchg\",(0-5)\r\n\r\nOK";
    if (!strcmp(line, "AT+CIND?"))
        return "+CIND: 0,0,0,0,0,0,5\r\n\r\nOK";
    if (!strcmp(line, "AT+BIND=?"))
        return "+BIND: (2)\r\n\r\nOK";
    if (!strcmp(line, "AT+BIND?"))
        return "+BIND: 2,1\r\n\r\nOK";
    if (!strncmp(line, "AT+XAPL=", 8))
        return "+XAPL=iPhone,2\r\n\r\nOK";
    if (sscanf(line, "AT+BIEV=2,%3u%c", &value, &extra) == 1 && value <= 100)
        *level = value;
    else if (sscanf(line, "AT+IPHONEACCEV=1,1,%1u%c", &value, &extra) == 1 && value <= 9)
        *level = (value + 1) * 10;
    else if (strncmp(line, "AT+CMER=", 8) && strncmp(line, "AT+BIND=", 8) &&
             strncmp(line, "AT+VGS=", 7) && strncmp(line, "AT+VGM=", 7))
        return "ERROR";
    return "OK";
}

static int parse_channel(const char *output)
{
    g_auto(GStrv) lines = g_strsplit(output, "\n", -1);
    for (int i = 0; lines[i] && lines[i + 1]; i++) {
        if (strcmp(g_strstrip(lines[i]), "RFCOMM (0x0003)"))
            continue;
        int channel;
        char tail;
        if (sscanf(g_strstrip(lines[i + 1]), "Protocol specific parameter #1: u/int8/bool %2d%c",
                   &channel, &tail) == 1 &&
            channel >= 1 && channel <= 30)
            return channel;
    }
    return -1;
}

int battery(bdaddr_t addr)
{
    char address[18];
    bt_ntoa(&addr, address);
    char *args[] = {
        "/usr/bin/timeout", "4", "/usr/sbin/sdpcontrol", "-a", address, "search", "111e", NULL};
    g_autofree char *output = NULL;
    int status;
    if (!g_spawn_sync(NULL, args, NULL, G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, &output, NULL,
                      &status, NULL) ||
        status != 0)
        errx(1, "Hands-free service lookup failed");
    int channel = parse_channel(output);
    if (channel < 0)
        errx(1, "No hands-free service on this device");
    alarm(8);
    struct sockaddr_rfcomm ra = {.rfcomm_len = sizeof(ra), .rfcomm_family = AF_BLUETOOTH};
    int fd = socket(PF_BLUETOOTH, SOCK_STREAM, BLUETOOTH_PROTO_RFCOMM);
    if (fd < 0 || bind(fd, (struct sockaddr *)&ra, sizeof(ra)) < 0)
        err(1, "RFCOMM");
    ra.rfcomm_bdaddr = addr;
    ra.rfcomm_channel = channel;
    if (connect(fd, (struct sockaddr *)&ra, sizeof(ra)) < 0)
        err(1, "Hands-free connection");
    char line[512], ch;
    size_t n = 0;
    int level = -1;
    while (level < 0 && read(fd, &ch, 1) == 1) {
        if (ch == '\n')
            continue;
        if (ch != '\r') {
            if (n >= sizeof(line) - 1 || ch == 0)
                break;
            line[n++] = ch;
            continue;
        }
        if (!n)
            continue;
        line[n] = 0;
        n = 0;
        if (dprintf(fd, "\r\n%s\r\n", reply(line, &level)) < 0)
            break;
    }
    close(fd);
    return level;
}
