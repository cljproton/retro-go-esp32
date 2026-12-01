#include "rg_system.h"
#include "rg_vpad.h"

#ifdef RG_ENABLE_VPAD

#include <stdlib.h>
#include <string.h>
#include <cJSON.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <unistd.h>

static int vpad_udp_sock = -1;
static uint32_t vpad_udp_state = 0;

static uint32_t key_from_id(const char *id)
{
    if (!id)
        return 0;
    if (!strcmp(id, "up")) return RG_KEY_UP;
    if (!strcmp(id, "down")) return RG_KEY_DOWN;
    if (!strcmp(id, "left")) return RG_KEY_LEFT;
    if (!strcmp(id, "right")) return RG_KEY_RIGHT;
    if (!strcmp(id, "select")) return RG_KEY_SELECT;
    if (!strcmp(id, "start")) return RG_KEY_START;
    if (!strcmp(id, "menu")) return RG_KEY_MENU;
    if (!strcmp(id, "option")) return RG_KEY_OPTION;
    if (!strcmp(id, "a")) return RG_KEY_A;
    if (!strcmp(id, "b")) return RG_KEY_B;
    if (!strcmp(id, "x")) return RG_KEY_X;
    if (!strcmp(id, "y")) return RG_KEY_Y;
    if (!strcmp(id, "l")) return RG_KEY_L;
    if (!strcmp(id, "r")) return RG_KEY_R;
    return 0;
}

static uint32_t key_from_dpad(const char *button)
{
    if (!button)
        return 0;
    if (!strcmp(button, "UP")) return RG_KEY_UP;
    if (!strcmp(button, "DOWN")) return RG_KEY_DOWN;
    if (!strcmp(button, "LEFT")) return RG_KEY_LEFT;
    if (!strcmp(button, "RIGHT")) return RG_KEY_RIGHT;
    return 0;
}

// DroidPad 报文：{"id":"...","type":"BUTTON","state":"PRESS"}
//              {"id":"dpad","type":"DPAD","button":"UP","state":"RELEASE"}
static void process_message(char *payload)
{
    cJSON *root = cJSON_Parse(payload);
    if (!root)
        return;

    const char *type = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "type"));
    uint32_t key = 0;

    if (type && !strcmp(type, "DPAD"))
        key = key_from_dpad(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "button")));
    else if (type && !strcmp(type, "BUTTON"))
        key = key_from_id(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "id")));

    const char *state = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "state"));
    if (key && state)
    {
        if (!strcmp(state, "PRESS"))
            vpad_udp_state |= key;
        else if (!strcmp(state, "RELEASE"))
            vpad_udp_state &= ~key;
        else if (!strcmp(state, "CLICK"))
            rg_vpad_pulse_key(key);
    }

    cJSON_Delete(root);
    rg_vpad_set_state(RG_VPAD_SRC_UDP, vpad_udp_state);
}

static void udp_task(void *arg)
{
    char buffer[512];

    while (true)
    {
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(vpad_udp_sock, &read_fds);
        struct timeval timeout = {.tv_sec = 0, .tv_usec = 100000};

        if (select(vpad_udp_sock + 1, &read_fds, NULL, NULL, &timeout) <= 0)
            continue;

        ssize_t len = recvfrom(vpad_udp_sock, buffer, sizeof(buffer) - 1, 0, NULL, NULL);
        if (len <= 0)
            continue;

        buffer[len] = '\0';
        process_message(buffer);
    }
}

bool rg_vpad_udp_init(void)
{
    vpad_udp_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (vpad_udp_sock < 0)
        return false;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(RG_VPAD_UDP_PORT);

    if (bind(vpad_udp_sock, (struct sockaddr *)&addr, sizeof(addr)) < 0)
    {
        close(vpad_udp_sock);
        vpad_udp_sock = -1;
        return false;
    }

    rg_task_create("rg_vpad_udp", &udp_task, NULL, 3072, RG_TASK_PRIORITY_3, -1);
    return true;
}

#endif
