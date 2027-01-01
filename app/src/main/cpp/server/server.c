#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
# include <winsock2.h>
# include <ws2tcpip.h>
# include <windows.h>
typedef SOCKET NbSocket;
typedef int NbSockLen;
# define NB_INVALID_SOCKET INVALID_SOCKET
# define nb_close closesocket
# define nb_last_error() WSAGetLastError()
# define NB_WOULD_BLOCK(e) ((e) == WSAEWOULDBLOCK)
#else
# include <arpa/inet.h>
# include <fcntl.h>
# include <netinet/in.h>
# include <sys/socket.h>
# include <sys/types.h>
# include <unistd.h>
typedef int NbSocket;
typedef socklen_t NbSockLen;
# define NB_INVALID_SOCKET (-1)
# define nb_close close
# define nb_last_error() errno
# define NB_WOULD_BLOCK(e) ((e) == EAGAIN || (e) == EWOULDBLOCK)
#endif

#define SERVER_MAX_PLAYERS 8
#define SERVER_MAX_CLIENTS 12
#define SERVER_NAME_LENGTH 15
#define SERVER_INPUT_CAPACITY 2048
#define SERVER_OUTPUT_CAPACITY 2048
#define SERVER_SNAPSHOT_INTERVAL_MS 50u
#define SERVER_SLEEP_TIMEOUT_MS 300000u
#define SERVER_CLIENT_TIMEOUT_MS 30000u
#define SERVER_MOVE_SPEED 190.0f
#define SERVER_DEFAULT_PORT 27570
#define SERVER_PROTOCOL_VERSION 1

typedef struct SavedPlayer {
    int valid;
    int id;
    char name[SERVER_NAME_LENGTH + 1];
    float x;
    float y;
    uint64_t sleepingSince;
} SavedPlayer;

typedef struct Client {
    NbSocket socket;
    int connected;
    int handshaken;
    int playerSlot;
    int lastSequence;
    int inputX;
    int inputY;
    float moveSpeed;
    uint64_t lastReceived;
    char input[SERVER_INPUT_CAPACITY];
    size_t inputLength;
    char output[SERVER_OUTPUT_CAPACITY];
    size_t outputLength;
    size_t outputOffset;
} Client;

static volatile sig_atomic_t g_running = 1;

#ifndef _WIN32
static void signalHandler(int signalNumber)
{
    (void)signalNumber;
    g_running = 0;
}
#endif
static SavedPlayer g_players[SERVER_MAX_PLAYERS];
static Client g_clients[SERVER_MAX_CLIENTS];
static uint32_t g_worldSeed = 0x91E10DA5u;
static uint64_t g_worldTick = 0;
static uint64_t g_lastSnapshot = 0;
static int g_nextPlayerId = 1;
static int g_gamePort = SERVER_DEFAULT_PORT;
static int g_discoveryPort = SERVER_DEFAULT_PORT + 1;
static const char g_serverName[] = "RAYMOB";

#ifdef _WIN32
static BOOL WINAPI consoleHandler(DWORD event)
{
    if (event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT ||
        event == CTRL_CLOSE_EVENT || event == CTRL_SHUTDOWN_EVENT) {
        g_running = 0;
        return TRUE;
    }
    return FALSE;
}
#endif

static uint64_t monotonicMilliseconds(void)
{
#ifdef _WIN32
    return (uint64_t)GetTickCount64();
#else
    struct timespec value;
    if (clock_gettime(CLOCK_MONOTONIC, &value) != 0) return 0;
    return (uint64_t)value.tv_sec * 1000u +
           (uint64_t)value.tv_nsec / 1000000u;
#endif
}

static void sleepMilliseconds(unsigned int milliseconds)
{
#ifdef _WIN32
    Sleep(milliseconds);
#else
    struct timespec delay;
    delay.tv_sec = (time_t)(milliseconds / 1000u);
    delay.tv_nsec = (long)(milliseconds % 1000u) * 1000000L;
    (void)nanosleep(&delay, NULL);
#endif
}

static int initializeSockets(void)
{
#ifdef _WIN32
    WSADATA data;
    return WSAStartup(MAKEWORD(2, 2), &data) == 0;
#else
    return 1;
#endif
}

static void shutdownSockets(void)
{
#ifdef _WIN32
    WSACleanup();
#endif
}

static int socketSetNonBlocking(NbSocket socketValue)
{
#ifdef _WIN32
    u_long mode = 1;
    return ioctlsocket(socketValue, FIONBIO, &mode) == 0;
#else
    int flags = fcntl(socketValue, F_GETFL, 0);
    return flags >= 0 &&
           fcntl(socketValue, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

static int sendFlags(void)
{
#ifdef MSG_NOSIGNAL
    return MSG_NOSIGNAL;
#else
    return 0;
#endif
}

static int socketSend(NbSocket socketValue, const char *data, size_t length)
{
#ifdef _WIN32
    if (length > (size_t)0x7fffffff) return -1;
    return send(socketValue, data, (int)length, 0);
#else
    return (int)send(socketValue, data, length, sendFlags());
#endif
}

static int socketReceive(NbSocket socketValue, char *data, size_t capacity)
{
#ifdef _WIN32
    if (capacity > (size_t)0x7fffffff) return -1;
    return recv(socketValue, data, (int)capacity, 0);
#else
    return (int)recv(socketValue, data, capacity, 0);
#endif
}

static void closeSocket(NbSocket *socketValue)
{
    if (socketValue == NULL || *socketValue == NB_INVALID_SOCKET) return;
    nb_close(*socketValue);
    *socketValue = NB_INVALID_SOCKET;
}

static int parseInteger(const char *text, int *value)
{
    char *end = NULL;
    long parsed;
    if (text == NULL || text[0] == '\0' || value == NULL) return 0;
    errno = 0;
    parsed = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' ||
        parsed < -2147483647L || parsed > 2147483647L) {
        return 0;
    }
    *value = (int)parsed;
    return 1;
}

static int parseFloatValue(const char *text, float *value)
{
    char *end = NULL;
    float parsed;
    if (text == NULL || text[0] == '\0' || value == NULL) return 0;
    errno = 0;
    parsed = strtof(text, &end);
    if (errno != 0 || end == text || *end != '\0' || !isfinite(parsed)) {
        return 0;
    }
    *value = parsed;
    return 1;
}

static int parseUnsignedSeed(const char *text, uint32_t *value)
{
    char *end = NULL;
    unsigned long parsed;
    if (text == NULL || text[0] == '\0' || value == NULL ||
        text[0] == '-') return 0;
    errno = 0;
    parsed = strtoul(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' ||
        parsed > 0xfffffffful) {
        return 0;
    }
    *value = (uint32_t)parsed;
    return 1;
}

static void sanitizePlayerName(const char *source, char destination[SERVER_NAME_LENGTH + 1])
{
    size_t output = 0;
    size_t i;
    if (destination == NULL) return;
    if (source != NULL) {
        for (i = 0; source[i] != '\0' && output < SERVER_NAME_LENGTH; ++i) {
            const unsigned char value = (unsigned char)source[i];
            if ((value >= 'a' && value <= 'z') ||
                (value >= 'A' && value <= 'Z') ||
                (value >= '0' && value <= '9') ||
                value == '_') {
                destination[output++] = (char)value;
            }
        }
    }
    if (output == 0) {
        memcpy(destination, "Player", 7);
    } else {
        destination[output] = '\0';
    }
}

static int activePlayerCount(void)
{
    int count = 0;
    int i;
    for (i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (g_clients[i].connected && g_clients[i].handshaken) ++count;
    }
    return count;
}

static int findSavedPlayerByName(const char *name)
{
    int i;
    for (i = 0; i < SERVER_MAX_PLAYERS; ++i) {
        if (g_players[i].valid && strcmp(g_players[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

static int findFreePlayerSlot(void)
{
    int i;
    for (i = 0; i < SERVER_MAX_PLAYERS; ++i) {
        if (!g_players[i].valid) return i;
    }
    return -1;
}

static int findFreeClientSlot(void)
{
    int i;
    for (i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (!g_clients[i].connected) return i;
    }
    return -1;
}

static int playerIsConnected(int playerSlot)
{
    int i;
    for (i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (g_clients[i].connected && g_clients[i].handshaken &&
            g_clients[i].playerSlot == playerSlot) return 1;
    }
    return 0;
}

static void resetClient(Client *client)
{
    if (client == NULL) return;
    closeSocket(&client->socket);
    memset(client, 0, sizeof(*client));
    client->socket = NB_INVALID_SOCKET;
    client->playerSlot = -1;
}

static void appendClientLine(Client *client, const char *line)
{
    size_t length;
    size_t pending;
    if (client == NULL || line == NULL || !client->connected) return;
    length = strlen(line);
    if (length == 0 || length >= sizeof(client->output)) return;

    pending = client->outputLength - client->outputOffset;
    if (client->outputOffset > 0) {
        memmove(client->output, client->output + client->outputOffset, pending);
        client->outputLength = pending;
        client->outputOffset = 0;
    }
    if (pending + length >= sizeof(client->output)) return;
    memcpy(client->output + pending, line, length);
    client->outputLength = pending + length;
}

static void queueClientSnapshot(Client *client, const char *line)
{
    size_t length;
    size_t pending;
    int controlPending = 0;

    if (client == NULL || line == NULL || !client->connected) return;
    length = strlen(line);
    if (length == 0 || length >= sizeof(client->output)) return;

    pending = client->outputLength - client->outputOffset;
    if (pending > 0) {
        const char *pendingData = client->output + client->outputOffset;
        controlPending =
            strncmp(pendingData, "WELCOME|", 8) == 0 ||
            strncmp(pendingData, "PONG|", 5) == 0 ||
            strncmp(pendingData, "ERROR|", 6) == 0;
    }

    if (client->outputOffset > 0 || controlPending) {
        if (client->outputOffset > 0) {
            memmove(client->output, client->output + client->outputOffset,
                    pending);
            client->outputLength = pending;
            client->outputOffset = 0;
        }
        if (pending + length >= sizeof(client->output)) return;
        memcpy(client->output + pending, line, length);
        client->outputLength = pending + length;
    } else {
        memcpy(client->output, line, length);
        client->outputLength = length;
        client->outputOffset = 0;
    }
}

static int flushClientOutput(Client *client)
{
    while (client != NULL && client->connected &&
           client->outputOffset < client->outputLength) {
        const size_t remaining = client->outputLength - client->outputOffset;
        const int sent = socketSend(client->socket,
            client->output + client->outputOffset, remaining);
        if (sent > 0) {
            client->outputOffset += (size_t)sent;
            continue;
        }
        if (sent < 0 && NB_WOULD_BLOCK(nb_last_error())) return 1;
        return 0;
    }
    if (client != NULL) {
        client->outputLength = 0;
        client->outputOffset = 0;
    }
    return 1;
}

static void disconnectClient(int clientIndex, uint64_t now)
{
    Client *client;
    SavedPlayer *player;
    if (clientIndex < 0 || clientIndex >= SERVER_MAX_CLIENTS) return;
    client = &g_clients[clientIndex];

    if (client->connected && client->handshaken &&
        client->playerSlot >= 0 &&
        client->playerSlot < SERVER_MAX_PLAYERS) {
        player = &g_players[client->playerSlot];
        player->sleepingSince = now;
        printf("Player %s disconnected; retaining slot %d for five minutes.\n",
               player->name, player->id);
    }

    resetClient(client);
}

static int queueErrorAndDisconnect(int clientIndex, const char *message)
{
    char line[256];
    Client *client = &g_clients[clientIndex];
    (void)snprintf(line, sizeof(line), "ERROR|%s\n", message);
    appendClientLine(client, line);
    (void)flushClientOutput(client);
    disconnectClient(clientIndex, monotonicMilliseconds());
    return 0;
}

static int attachPlayer(Client *client, const char *requestedName)
{
    char name[SERVER_NAME_LENGTH + 1];
    int playerSlot;
    int clientIndex;
    int i;

    if (client == NULL) return 0;
    sanitizePlayerName(requestedName, name);
    playerSlot = findSavedPlayerByName(name);

    if (playerSlot >= 0) {
        if (playerIsConnected(playerSlot)) return -1;
        if (monotonicMilliseconds() - g_players[playerSlot].sleepingSince >
            SERVER_SLEEP_TIMEOUT_MS) {
            memset(&g_players[playerSlot], 0, sizeof(g_players[playerSlot]));
            playerSlot = -1;
        }
    }

    if (playerSlot < 0) playerSlot = findFreePlayerSlot();
    if (playerSlot < 0) return -2;

    clientIndex = (int)(client - g_clients);
    if (clientIndex < 0 || clientIndex >= SERVER_MAX_CLIENTS) return 0;

    if (!g_players[playerSlot].valid) {
        SavedPlayer *player = &g_players[playerSlot];
        memset(player, 0, sizeof(*player));
        player->valid = 1;
        player->id = g_nextPlayerId++;
        (void)snprintf(player->name, sizeof(player->name), "%s", name);
        player->x = 24.0f * 48.0f + 24.0f +
                    (float)(playerSlot % 4) * 38.0f;
        player->y = 24.0f * 48.0f + 24.0f +
                    (float)(playerSlot / 4) * 38.0f;
    }

    client->handshaken = 1;
    client->playerSlot = playerSlot;
    client->lastSequence = 0;
    client->inputX = 0;
    client->inputY = 0;
    client->moveSpeed = SERVER_MOVE_SPEED;
    client->lastReceived = monotonicMilliseconds();
    g_players[playerSlot].sleepingSince = 0;

    for (i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (i != clientIndex && g_clients[i].connected &&
            g_clients[i].handshaken &&
            g_clients[i].playerSlot == playerSlot) {
            return 0;
        }
    }

    {
        char welcome[160];
        (void)snprintf(welcome, sizeof(welcome),
            "WELCOME|%d|%d|%u|%.2f|%.2f\n",
            SERVER_PROTOCOL_VERSION, g_players[playerSlot].id,
            (unsigned int)g_worldSeed,
            g_players[playerSlot].x, g_players[playerSlot].y);
        appendClientLine(client, welcome);
    }

    printf("Player %s joined as id %d (%d/%d).\n",
           g_players[playerSlot].name, g_players[playerSlot].id,
           activePlayerCount(), SERVER_MAX_PLAYERS);
    return 1;
}

static int parseInputLine(Client *client, char *line)
{
    char *fields[8];
    int count = 0;
    char *cursor = line;
    char *separator;
    int version;
    int sequence;
    int dx;
    int dy;
    float moveSpeed;

    while (count < 8) {
        fields[count++] = cursor;
        separator = strchr(cursor, '|');
        if (separator == NULL) break;
        *separator = '\0';
        cursor = separator + 1;
    }

    if (count < 2) return 0;

    if (strcmp(fields[0], "HELLO") == 0) {
        if (client->handshaken || count != 3 ||
            !parseInteger(fields[1], &version) ||
            version != SERVER_PROTOCOL_VERSION) return 0;
        return attachPlayer(client, fields[2]);
    }

    if (!client->handshaken) return 0;

    if (strcmp(fields[0], "INPUT") == 0) {
        if (count != 6 ||
            !parseInteger(fields[1], &version) ||
            version != SERVER_PROTOCOL_VERSION ||
            !parseInteger(fields[2], &sequence) ||
            !parseInteger(fields[3], &dx) ||
            !parseInteger(fields[4], &dy) ||
            !parseFloatValue(fields[5], &moveSpeed)) return 0;
        if (sequence <= client->lastSequence || sequence < 0) return 1;
        client->lastSequence = sequence;
        client->inputX = dx < -1 ? -1 : dx > 1 ? 1 : dx;
        client->inputY = dy < -1 ? -1 : dy > 1 ? 1 : dy;
        if (moveSpeed < 80.0f) moveSpeed = 80.0f;
        if (moveSpeed > 320.0f) moveSpeed = 320.0f;
        client->moveSpeed = moveSpeed;
        return 1;
    }

    if (strcmp(fields[0], "PING") == 0 && count == 2 &&
        strcmp(fields[1], "1") == 0) {
        appendClientLine(client, "PONG|1\n");
        return 1;
    }

    return 0;
}

static void processClientInput(int clientIndex, uint64_t now)
{
    Client *client = &g_clients[clientIndex];
    char data[1024];
    int received;

    for (;;) {
        received = socketReceive(client->socket, data, sizeof(data));
        if (received > 0) {
            size_t offset = 0;
            client->lastReceived = now;
            if (client->inputLength + (size_t)received >=
                sizeof(client->input)) {
                (void)queueErrorAndDisconnect(clientIndex, "INPUT_TOO_LARGE");
                return;
            }
            memcpy(client->input + client->inputLength, data,
                   (size_t)received);
            client->inputLength += (size_t)received;
            client->input[client->inputLength] = '\0';

            while (offset < client->inputLength) {
                char *newline = memchr(client->input + offset, '\n',
                                       client->inputLength - offset);
                size_t lineLength;
                char *line;
                if (newline == NULL) break;
                lineLength = (size_t)(newline - (client->input + offset));
                if (lineLength > 512) {
                    (void)queueErrorAndDisconnect(clientIndex, "LINE_TOO_LONG");
                    return;
                }
                client->input[offset + lineLength] = '\0';
                line = client->input + offset;
                if (lineLength > 0 && line[lineLength - 1] == '\r') {
                    line[lineLength - 1] = '\0';
                }
                {
                    const int parseResult = parseInputLine(client, line);
                    if (parseResult <= 0) {
                        const char *reason = parseResult == -2 ? "SERVER_FULL" :
                            parseResult == -1 ? "NAME_IN_USE" : "BAD_REQUEST";
                        (void)queueErrorAndDisconnect(clientIndex, reason);
                        return;
                    }
                }
                offset += lineLength + 1;
            }

            if (offset > 0) {
                const size_t remaining = client->inputLength - offset;
                memmove(client->input, client->input + offset, remaining);
                client->inputLength = remaining;
                client->input[remaining] = '\0';
            }
            continue;
        }

        if (received == 0) {
            disconnectClient(clientIndex, now);
            return;
        }
        if (NB_WOULD_BLOCK(nb_last_error())) break;
#ifndef _WIN32
        if (nb_last_error() == EINTR) continue;
#else
        if (nb_last_error() == WSAEINTR) continue;
#endif
        disconnectClient(clientIndex, now);
        return;
    }
}

static NbSocket createTcpListener(int port)
{
    NbSocket socketValue;
    struct sockaddr_in address;
    int reuse = 1;

    socketValue = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (socketValue == NB_INVALID_SOCKET) return NB_INVALID_SOCKET;
#ifdef _WIN32
    (void)setsockopt(socketValue, SOL_SOCKET, SO_REUSEADDR,
        (const char *)&reuse, (int)sizeof(reuse));
#else
    (void)setsockopt(socketValue, SOL_SOCKET, SO_REUSEADDR,
        &reuse, (socklen_t)sizeof(reuse));
#endif

    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons((unsigned short)port);

    if (bind(socketValue, (struct sockaddr *)&address,
             (NbSockLen)sizeof(address)) != 0 ||
        listen(socketValue, SERVER_MAX_CLIENTS) != 0 ||
        !socketSetNonBlocking(socketValue)) {
        nb_close(socketValue);
        return NB_INVALID_SOCKET;
    }
    return socketValue;
}

static NbSocket createUdpDiscoverySocket(int port)
{
    NbSocket socketValue;
    struct sockaddr_in address;
    int reuse = 1;

    socketValue = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socketValue == NB_INVALID_SOCKET) return NB_INVALID_SOCKET;
#ifdef _WIN32
    (void)setsockopt(socketValue, SOL_SOCKET, SO_REUSEADDR,
        (const char *)&reuse, (int)sizeof(reuse));
#else
    (void)setsockopt(socketValue, SOL_SOCKET, SO_REUSEADDR,
        &reuse, (socklen_t)sizeof(reuse));
#endif
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons((unsigned short)port);

    if (bind(socketValue, (struct sockaddr *)&address,
             (NbSockLen)sizeof(address)) != 0 ||
        !socketSetNonBlocking(socketValue)) {
        nb_close(socketValue);
        return NB_INVALID_SOCKET;
    }
    return socketValue;
}

static void processDiscovery(NbSocket socketValue)
{
    char request[128];
    struct sockaddr_in from;
    NbSockLen fromLength = (NbSockLen)sizeof(from);
    int received;

    received = (int)recvfrom(socketValue, request, sizeof(request) - 1, 0,
        (struct sockaddr *)&from, &fromLength);
    if (received <= 0) return;
    request[received] = '\0';
    if (strcmp(request, "NBAPP_DISCOVER|1") != 0) return;

    {
        char response[192];
        const int active = activePlayerCount();
        const int length = snprintf(response, sizeof(response),
            "NBAPP_SERVER|1|%d|%d|%d|%s",
            g_gamePort, active, SERVER_MAX_PLAYERS, g_serverName);
        if (length > 0 && (size_t)length < sizeof(response)) {
            (void)sendto(socketValue, response, length, 0,
                (struct sockaddr *)&from, fromLength);
        }
    }
}

static void acceptClients(NbSocket listener, uint64_t now)
{
    for (;;) {
        struct sockaddr_in remote;
        NbSockLen remoteLength = (NbSockLen)sizeof(remote);
        NbSocket peer = accept(listener, (struct sockaddr *)&remote,
                               &remoteLength);
        int slot;
        if (peer == NB_INVALID_SOCKET) {
            if (NB_WOULD_BLOCK(nb_last_error())) return;
            return;
        }

        slot = findFreeClientSlot();
        if (slot < 0 || !socketSetNonBlocking(peer)) {
            static const char full[] = "ERROR|SERVER_BUSY\n";
            (void)socketSend(peer, full, sizeof(full) - 1);
            nb_close(peer);
            continue;
        }

        memset(&g_clients[slot], 0, sizeof(g_clients[slot]));
        g_clients[slot].socket = peer;
        g_clients[slot].connected = 1;
        g_clients[slot].playerSlot = -1;
        g_clients[slot].lastReceived = now;
        printf("TCP connection accepted.\n");
    }
}

static void updatePlayers(float deltaSeconds)
{
    int i;
    if (activePlayerCount() == 0) return;

    if (deltaSeconds < 0.0f) deltaSeconds = 0.0f;
    if (deltaSeconds > 0.05f) deltaSeconds = 0.05f;

    for (i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        Client *client = &g_clients[i];
        SavedPlayer *player;
        float dx;
        float dy;
        float length;

        if (!client->connected || !client->handshaken ||
            client->playerSlot < 0 ||
            client->playerSlot >= SERVER_MAX_PLAYERS) continue;

        player = &g_players[client->playerSlot];
        dx = (float)client->inputX;
        dy = (float)client->inputY;
        length = dx * dx + dy * dy;
        if (length > 0.0f) {
            if (length > 1.0f) {
                const float inverseLength = 1.0f / sqrtf(length);
                dx *= inverseLength;
                dy *= inverseLength;
            }
            player->x += dx * client->moveSpeed * deltaSeconds;
            player->y += dy * client->moveSpeed * deltaSeconds;
        }
    }

}

static void expireSleepingPlayers(uint64_t now)
{
    int i;
    for (i = 0; i < SERVER_MAX_PLAYERS; ++i) {
        SavedPlayer *player = &g_players[i];
        if (!player->valid || playerIsConnected(i) ||
            player->sleepingSince == 0) continue;
        if (now - player->sleepingSince >= SERVER_SLEEP_TIMEOUT_MS) {
            printf("Sleeping player %s expired.\n", player->name);
            memset(player, 0, sizeof(*player));
        }
    }
}

static void broadcastSnapshots(void)
{
    int clientIndex;
    char snapshot[SERVER_OUTPUT_CAPACITY];

    for (clientIndex = 0; clientIndex < SERVER_MAX_CLIENTS; ++clientIndex) {
        Client *client = &g_clients[clientIndex];
        size_t used;
        int i;
        int count = 0;

        if (!client->connected || !client->handshaken) continue;

        used = (size_t)snprintf(snapshot, sizeof(snapshot),
            "SNAP|%d|%llu|", SERVER_PROTOCOL_VERSION,
            (unsigned long long)g_worldTick);
        for (i = 0; i < SERVER_MAX_PLAYERS; ++i) {
            const SavedPlayer *player = &g_players[i];
            int written;
            const int sleeping = player->valid && !playerIsConnected(i);
            if (!player->valid) continue;
            if (used >= sizeof(snapshot)) break;

            written = snprintf(snapshot + used, sizeof(snapshot) - used,
                "%s%d,%.2f,%.2f,%d,%s",
                count == 0 ? "" : ";",
                player->id, player->x, player->y, sleeping,
                player->name);
            if (written < 0 || (size_t)written >= sizeof(snapshot) - used) {
                used = sizeof(snapshot);
                break;
            }
            used += (size_t)written;
            ++count;
        }

        if (used < sizeof(snapshot) - 2) {
            snapshot[used++] = '\n';
            snapshot[used] = '\0';
            queueClientSnapshot(client, snapshot);
        }
    }
}

static int parseArguments(int argc, char **argv)
{
    int i;
    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            if (!parseInteger(argv[++i], &g_gamePort) ||
                g_gamePort < 1 || g_gamePort > 65534) return 0;
            g_discoveryPort = g_gamePort + 1;
        } else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) {
            if (!parseUnsignedSeed(argv[++i], &g_worldSeed)) return 0;
            if (g_worldSeed == 0u) g_worldSeed = 0x91E10DA5u;
        } else if (strcmp(argv[i], "--help") == 0) {
            printf("Usage: nbapp_server [--port 27570] [--seed 2447447461]\n");
            return 2;
        } else {
            return 0;
        }
    }
    return 1;
}

int main(int argc, char **argv)
{
    NbSocket listener = NB_INVALID_SOCKET;
    NbSocket discovery = NB_INVALID_SOCKET;
    uint64_t previousTick;
    int parseResult = parseArguments(argc, argv);

    if (parseResult == 2) return 0;
    if (!parseResult) {
        fprintf(stderr, "Invalid arguments. Use --help.\n");
        return 2;
    }
    if (!initializeSockets()) {
        fprintf(stderr, "Socket initialization failed.\n");
        return 1;
    }

#ifdef _WIN32
    SetConsoleCtrlHandler(consoleHandler, TRUE);
#else
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);
#endif

    listener = createTcpListener(g_gamePort);
    if (listener == NB_INVALID_SOCKET) {
        fprintf(stderr, "Could not listen on TCP port %d.\n", g_gamePort);
        shutdownSockets();
        return 1;
    }

    discovery = createUdpDiscoverySocket(g_discoveryPort);
    if (discovery == NB_INVALID_SOCKET) {
        fprintf(stderr, "Could not bind UDP discovery port %d.\n",
                g_discoveryPort);
        closeSocket(&listener);
        shutdownSockets();
        return 1;
    }

    printf("NBAPP dedicated server %d\n", SERVER_PROTOCOL_VERSION);
    printf("TCP: %d | UDP discovery: %d | slots: %d | seed: %u\n",
           g_gamePort, g_discoveryPort, SERVER_MAX_PLAYERS,
           (unsigned int)g_worldSeed);
    printf("World simulation pauses while no players are connected.\n");
    printf("Press Ctrl+C to stop.\n");

    previousTick = monotonicMilliseconds();
    while (g_running) {
        const uint64_t now = monotonicMilliseconds();
        const uint64_t elapsed = now - previousTick;
        const float deltaSeconds = (float)elapsed / 1000.0f;
        int i;

        previousTick = now;
        acceptClients(listener, now);
        processDiscovery(discovery);

        for (i = 0; i < SERVER_MAX_CLIENTS; ++i) {
            Client *client = &g_clients[i];
            if (!client->connected) continue;
            processClientInput(i, now);
            if (client->connected &&
                !flushClientOutput(client)) {
                disconnectClient(i, now);
                continue;
            }
            if (client->connected &&
                now - client->lastReceived > SERVER_CLIENT_TIMEOUT_MS) {
                disconnectClient(i, now);
            }
        }

        expireSleepingPlayers(now);
        updatePlayers(deltaSeconds);

        if (activePlayerCount() > 0 &&
            now - g_lastSnapshot >= SERVER_SNAPSHOT_INTERVAL_MS) {
            g_lastSnapshot = now;
            ++g_worldTick;
            broadcastSnapshots();
        }

        sleepMilliseconds(5);
    }

    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (g_clients[i].connected) disconnectClient(i, monotonicMilliseconds());
    }
    closeSocket(&discovery);
    closeSocket(&listener);
    shutdownSockets();
    printf("Server stopped.\n");
    return 0;
}
