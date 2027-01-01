#define _POSIX_C_SOURCE 200809L

#include "net_session.h"

#include <stdio.h>
#include <time.h>

static void sleepMilliseconds(unsigned int milliseconds)
{
    struct timespec delay;
    delay.tv_sec = (time_t)(milliseconds / 1000u);
    delay.tv_nsec = (long)(milliseconds % 1000u) * 1000000L;
    (void)nanosleep(&delay, NULL);
}

int main(void)
{
    NetSession session;
    char error[128];
    int i;
    int ready = 0;
    int moved = 0;
    NetSessionInit(&session);

    if (!NetSessionConnect(&session, "127.0.0.1", 28470,
                           "Player7", error, sizeof(error))) {
        fprintf(stderr, "NetSessionConnect failed: %s\n", error);
        return 1;
    }

    for (i = 0; i < 300; ++i) {
        NetSessionUpdate(&session, 0.01f);
        if (NetSessionIsReady(&session)) {
            ready = 1;
            break;
        }
        sleepMilliseconds(5);
    }

    if (!ready || session.playerId <= 0 || session.worldSeed != 777u) {
        fprintf(stderr, "Bad WELCOME: ready=%d id=%d seed=%u error=%s\n",
                ready, session.playerId, (unsigned int)session.worldSeed,
                NetSessionLastError(&session));
        NetSessionDisconnect(&session);
        return 2;
    }

    NetSessionSetInput(&session, 1, 0);
    for (i = 0; i < 300; ++i) {
        int count = 0;
        int j;
        const NetRemotePlayer *players;
        NetSessionUpdate(&session, 0.01f);
        players = NetSessionPlayers(&session, &count);
        for (j = 0; j < count; ++j) {
            if (players[j].id == session.playerId &&
                players[j].x > session.playerX + 30.0f) {
                moved = 1;
                break;
            }
        }
        if (moved) break;
        sleepMilliseconds(5);
    }

    NetSessionSetInput(&session, 0, 0);
    NetSessionDisconnect(&session);

    if (!moved) {
        fprintf(stderr, "No authoritative movement snapshot received\n");
        return 3;
    }

    puts("net_session_client_test passed: welcome, seed, input, snapshot");
    return 0;
}
