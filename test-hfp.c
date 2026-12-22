// SPDX-License-Identifier: BSD-2-Clause
#include "hfp.c"

int main(void)
{
    int level = -1;
    g_assert_cmpstr(reply("AT+BRSF=703", &level), ==, "+BRSF: 1024\r\n\r\nOK");
    g_assert_cmpstr(reply("AT+CIND?", &level), !=, "ERROR");
    g_assert_cmpstr(reply("AT+XAPL=000D-0001-0101,2", &level), !=, "ERROR");
    g_assert_cmpint(level, ==, -1);
    g_assert_cmpstr(reply("AT+IPHONEACCEV=1,1,5", &level), ==, "OK");
    g_assert_cmpint(level, ==, 60);
    reply("AT+IPHONEACCEV=1,1,9", &level);
    g_assert_cmpint(level, ==, 100);
    reply("AT+BIEV=2,0", &level);
    g_assert_cmpint(level, ==, 0);
    reply("AT+BIEV=2,83", &level);
    g_assert_cmpint(level, ==, 83);
    const char *invalid[] = {"AT+BIEV=2,101",
                             "AT+BIEV=2,10x",
                             "AT+BIEV=2,-1",
                             "AT+IPHONEACCEV=1,1,15",
                             "AT+IPHONEACCEV=1,2,0",
                             "ATD1234",
                             NULL};
    for (int i = 0; invalid[i]; i++) {
        g_assert_cmpstr(reply(invalid[i], &level), ==, "ERROR");
        g_assert_cmpint(level, ==, 83);
    }
    g_assert_cmpint(
        parse_channel(
            " L2CAP (0x0100)\n RFCOMM (0x0003)\n Protocol specific parameter #1: u/int8/bool 2\n"),
        ==, 2);
    g_assert_cmpint(
        parse_channel("RFCOMM (0x0003)\nProtocol specific parameter #1: u/int8/bool 31"), ==, -1);
    g_assert_cmpint(parse_channel("Protocol specific parameter #1: u/int8/bool 2"), ==, -1);
}
