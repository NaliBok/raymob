#ifndef NBAPP_NET_SESSION_H
#define NBAPP_NET_SESSION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NET_SESSION_MAX_PLAYERS 8
#define NET_SESSION_NAME_LENGTH 15

typedef struct NetRemotePlayer {
    int id;
    float x;
    float y;
    int sleeping;
    char name[NET_SESSION_NAME_LENGTH + 1];
} NetRemotePlayer;

typedef struct NetSession {
    intptr_t socketValue;
    int connected;
    int ready;
    int playerId;
    uint32_t worldSeed;
    uint64_t worldTick;
    float playerX;
    float playerY;
    int inputSequence;
    int inputX;
    int inputY;
    float moveSpeed;
    float sendTimer;
    char inputBuffer[8192];
    size_t inputLength;
    char outputBuffer[4096];
    size_t outputLength;
    size_t outputOffset;
    int playerCount;
    NetRemotePlayer players[NET_SESSION_MAX_PLAYERS];
    char lastError[128];
} NetSession;

typedef struct NetDiscoveredServer {
    char name[32];
    char address[16];
    int port;
    int players;
    int capacity;
} NetDiscoveredServer;

void NetSessionInit(NetSession *session);
bool NetSessionConnect(NetSession *session, const char *host, int port,
                       const char *playerName, char *error, size_t errorCapacity);
void NetSessionDisconnect(NetSession *session);
void NetSessionSetInput(NetSession *session, int dx, int dy);
void NetSessionSetMoveSpeed(NetSession *session, float moveSpeed);
void NetSessionUpdate(NetSession *session, float deltaSeconds);
bool NetSessionIsConnected(const NetSession *session);
bool NetSessionIsReady(const NetSession *session);
const NetRemotePlayer *NetSessionPlayers(const NetSession *session, int *count);
const char *NetSessionLastError(const NetSession *session);
void NetSessionClearError(NetSession *session);

int NetDiscoverServers(NetDiscoveredServer *servers, int capacity,
                       int discoveryPort, int durationMilliseconds);

#endif
