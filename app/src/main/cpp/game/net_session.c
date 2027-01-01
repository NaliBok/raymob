#define _POSIX_C_SOURCE 200809L

#include "net_session.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
# include <winsock2.h>
# include <ws2tcpip.h>
typedef SOCKET NetSocket;
typedef int NetSockLen;
# define NET_INVALID_SOCKET INVALID_SOCKET
# define net_close closesocket
# define net_error() WSAGetLastError()
# define NET_WOULD_BLOCK(e) ((e) == WSAEWOULDBLOCK || (e) == WSAEINPROGRESS)
# define NET_INTERRUPTED(e) ((e) == WSAEINTR)
#else
# include <arpa/inet.h>
# include <fcntl.h>
# include <netdb.h>
# include <netinet/in.h>
# include <netinet/tcp.h>
# include <sys/select.h>
# include <sys/socket.h>
# include <sys/types.h>
# include <unistd.h>
typedef int NetSocket;
typedef socklen_t NetSockLen;
# define NET_INVALID_SOCKET (-1)
# define net_close close
# define net_error() errno
# define NET_WOULD_BLOCK(e) ((e) == EAGAIN || (e) == EWOULDBLOCK || (e) == EINPROGRESS)
# define NET_INTERRUPTED(e) ((e) == EINTR)
#endif

#define NET_PROTOCOL_VERSION 1
#define NET_MAX_LINE 512

static int g_socketStartupAttempted = 0;
static int g_socketStartupReady = 0;

static int ensureSocketStartup(void)
{
    if (g_socketStartupAttempted) return g_socketStartupReady;
    g_socketStartupAttempted = 1;
#ifdef _WIN32
    {
        WSADATA data;
        g_socketStartupReady = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }
#else
    g_socketStartupReady = 1;
#endif
    return g_socketStartupReady;
}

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

static void setError(char *destination, size_t capacity, const char *message)
{
    if (destination == NULL || capacity == 0) return;
    (void)snprintf(destination, capacity, "%s",
                   message != NULL ? message : "Network error");
}

static void setSessionError(NetSession *session, const char *message)
{
    if (session == NULL) return;
    (void)snprintf(session->lastError, sizeof(session->lastError), "%s",
                   message != NULL ? message : "Network error");
}

static NetSocket getSocket(const NetSession *session)
{
    if (session == NULL) return NET_INVALID_SOCKET;
    return (NetSocket)session->socketValue;
}

static int setNonBlocking(NetSocket socketValue)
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

static int setNoDelay(NetSocket socketValue)
{
    int enabled = 1;
#ifdef _WIN32
    return setsockopt(socketValue, IPPROTO_TCP, TCP_NODELAY,
                      (const char *)&enabled, (int)sizeof(enabled)) == 0;
#else
    return setsockopt(socketValue, IPPROTO_TCP, TCP_NODELAY,
                      &enabled, (socklen_t)sizeof(enabled)) == 0;
#endif
}

static int connectWithTimeout(NetSocket socketValue,
                              const struct sockaddr *address,
                              NetSockLen addressLength,
                              int timeoutMilliseconds)
{
    int result = connect(socketValue, address, addressLength);
    if (result == 0) return 1;
    if (!NET_WOULD_BLOCK(net_error())) return 0;

    {
        fd_set writeSet;
        struct timeval timeout;
        FD_ZERO(&writeSet);
        FD_SET(socketValue, &writeSet);
        timeout.tv_sec = timeoutMilliseconds / 1000;
        timeout.tv_usec = (timeoutMilliseconds % 1000) * 1000;
#ifdef _WIN32
        result = select(0, NULL, &writeSet, NULL, &timeout);
#else
        result = select(socketValue + 1, NULL, &writeSet, NULL, &timeout);
#endif
        if (result <= 0) return 0;
    }

    {
        int socketError = 0;
#ifdef _WIN32
        int optionLength = (int)sizeof(socketError);
        if (getsockopt(socketValue, SOL_SOCKET, SO_ERROR,
                       (char *)&socketError, &optionLength) != 0) return 0;
#else
        socklen_t optionLength = (socklen_t)sizeof(socketError);
        if (getsockopt(socketValue, SOL_SOCKET, SO_ERROR,
                       &socketError, &optionLength) != 0) return 0;
#endif
        return socketError == 0;
    }
}

static int sendFlags(void)
{
#ifdef MSG_NOSIGNAL
    return MSG_NOSIGNAL;
#else
    return 0;
#endif
}

static int socketSend(NetSocket socketValue, const char *data, size_t length)
{
#ifdef _WIN32
    if (length > (size_t)0x7fffffff) return -1;
    return send(socketValue, data, (int)length, 0);
#else
    return (int)send(socketValue, data, length, sendFlags());
#endif
}

static int socketReceive(NetSocket socketValue, char *data, size_t capacity)
{
#ifdef _WIN32
    if (capacity > (size_t)0x7fffffff) return -1;
    return recv(socketValue, data, (int)capacity, 0);
#else
    return (int)recv(socketValue, data, capacity, 0);
#endif
}

static void sanitizeName(const char *source, char destination[NET_SESSION_NAME_LENGTH + 1])
{
    size_t input;
    size_t output = 0;
    if (source != NULL) {
        for (input = 0; source[input] != '\0' &&
             output < NET_SESSION_NAME_LENGTH; ++input) {
            const unsigned char value = (unsigned char)source[input];
            if ((value >= 'a' && value <= 'z') ||
                (value >= 'A' && value <= 'Z') ||
                (value >= '0' && value <= '9') || value == '_') {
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

static int parseInteger(const char *text, int *value)
{
    char *end = NULL;
    long parsed;
    if (text == NULL || text[0] == '\0' || value == NULL) return 0;
    errno = 0;
    parsed = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' ||
        parsed < -2147483647L || parsed > 2147483647L) return 0;
    *value = (int)parsed;
    return 1;
}

static int parseUnsigned(const char *text, uint32_t *value)
{
    char *end = NULL;
    unsigned long parsed;
    if (text == NULL || text[0] == '\0' || value == NULL ||
        text[0] == '-') return 0;
    errno = 0;
    parsed = strtoul(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' ||
        parsed > 0xfffffffful) return 0;
    *value = (uint32_t)parsed;
    return 1;
}

static int parseUnsigned64(const char *text, uint64_t *value)
{
    char *end = NULL;
    unsigned long long parsed;
    if (text == NULL || text[0] == '\0' || value == NULL ||
        text[0] == '-') return 0;
    errno = 0;
    parsed = strtoull(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0') return 0;
    *value = (uint64_t)parsed;
    return 1;
}

static int parseFloat(const char *text, float *value)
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

static int splitFields(char *text, char delimiter, char **fields, int capacity)
{
    int count = 0;
    char *cursor = text;
    if (text == NULL || fields == NULL || capacity <= 0) return 0;

    while (count < capacity) {
        char *separator;
        fields[count++] = cursor;
        separator = strchr(cursor, delimiter);
        if (separator == NULL) break;
        *separator = '\0';
        cursor = separator + 1;
        if (count == capacity && strchr(cursor, delimiter) != NULL) return -1;
    }
    return count;
}

static int appendOutput(NetSession *session, const char *line)
{
    size_t length;
    size_t pending;
    if (session == NULL || line == NULL || !session->connected) return 0;

    length = strlen(line);
    if (length == 0 || length >= sizeof(session->outputBuffer)) return 0;

    pending = session->outputLength - session->outputOffset;
    if (session->outputOffset > 0) {
        memmove(session->outputBuffer,
                session->outputBuffer + session->outputOffset, pending);
        session->outputLength = pending;
        session->outputOffset = 0;
    }
    if (pending + length >= sizeof(session->outputBuffer)) return 0;

    memcpy(session->outputBuffer + pending, line, length);
    session->outputLength = pending + length;
    return 1;
}

static int flushOutput(NetSession *session)
{
    NetSocket socketValue;
    if (session == NULL || !session->connected) return 0;
    socketValue = getSocket(session);

    while (session->outputOffset < session->outputLength) {
        const size_t remaining = session->outputLength - session->outputOffset;
        const int sent = socketSend(socketValue,
            session->outputBuffer + session->outputOffset, remaining);
        if (sent > 0) {
            session->outputOffset += (size_t)sent;
            continue;
        }
        if (sent < 0 && NET_INTERRUPTED(net_error())) continue;
        if (sent < 0 && NET_WOULD_BLOCK(net_error())) return 1;
        return 0;
    }
    session->outputLength = 0;
    session->outputOffset = 0;
    return 1;
}

static int parseWelcome(NetSession *session, char *line)
{
    char *fields[6];
    int id;
    int version;
    uint32_t seed;
    float x;
    float y;
    if (splitFields(line, '|', fields, 6) != 6 ||
        strcmp(fields[0], "WELCOME") != 0 ||
        !parseInteger(fields[1], &version) ||
        version != NET_PROTOCOL_VERSION ||
        !parseInteger(fields[2], &id) || id < 0 ||
        !parseUnsigned(fields[3], &seed) ||
        !parseFloat(fields[4], &x) || !parseFloat(fields[5], &y)) {
        return 0;
    }
    session->playerId = id;
    session->worldSeed = seed;
    session->playerX = x;
    session->playerY = y;
    session->ready = 1;
    return 1;
}

static int parseSnapshot(NetSession *session, char *line)
{
    char *fields[4];
    int version;
    int i;
    int count = 0;
    uint64_t tick;

    if (splitFields(line, '|', fields, 4) != 4 ||
        strcmp(fields[0], "SNAP") != 0 ||
        !parseInteger(fields[1], &version) ||
        version != NET_PROTOCOL_VERSION ||
        !parseUnsigned64(fields[2], &tick)) return 0;
    session->worldTick = tick;

    if (fields[3][0] != '\0') {
        char *cursor = fields[3];
        while (cursor != NULL && count < NET_SESSION_MAX_PLAYERS) {
            char *entry = cursor;
            char *separator = strchr(cursor, ';');
            char *playerFields[5];
            NetRemotePlayer *player;
            if (separator != NULL) {
                *separator = '\0';
                cursor = separator + 1;
            } else {
                cursor = NULL;
            }

            if (entry[0] == '\0') continue;
            if (splitFields(entry, ',', playerFields, 5) != 5) return 0;

            player = &session->players[count];
            memset(player, 0, sizeof(*player));
            if (!parseInteger(playerFields[0], &player->id) ||
                player->id < 0 ||
                !parseFloat(playerFields[1], &player->x) ||
                !parseFloat(playerFields[2], &player->y) ||
                !parseInteger(playerFields[3], &player->sleeping) ||
                (player->sleeping != 0 && player->sleeping != 1) ||
                strlen(playerFields[4]) > NET_SESSION_NAME_LENGTH) {
                return 0;
            }
            (void)snprintf(player->name, sizeof(player->name), "%s",
                           playerFields[4]);
            ++count;
        }
        if (cursor != NULL) return 0;
    }

    for (i = count; i < NET_SESSION_MAX_PLAYERS; ++i) {
        memset(&session->players[i], 0, sizeof(session->players[i]));
    }
    session->playerCount = count;
    return 1;
}

static int processLine(NetSession *session, char *line)
{
    if (strncmp(line, "WELCOME|", 8) == 0) {
        return parseWelcome(session, line);
    }
    if (strncmp(line, "SNAP|", 5) == 0) {
        return parseSnapshot(session, line);
    }
    if (strcmp(line, "PONG|1") == 0) return 1;
    if (strncmp(line, "ERROR|", 6) == 0) {
        setSessionError(session, line + 6);
        return 0;
    }
    return 0;
}

static void closeSessionSocket(NetSession *session)
{
    NetSocket socketValue;
    if (session == NULL || !session->connected) return;
    socketValue = getSocket(session);
    if (socketValue != NET_INVALID_SOCKET) net_close(socketValue);
    session->socketValue = (intptr_t)-1;
    session->connected = 0;
    session->ready = 0;
    session->playerId = -1;
    session->inputLength = 0;
    session->outputLength = 0;
    session->outputOffset = 0;
    session->playerCount = 0;
    session->worldTick = 0;
    session->worldSeed = 0;
    session->playerX = 0.0f;
    session->playerY = 0.0f;
}

void NetSessionInit(NetSession *session)
{
    if (session == NULL) return;
    memset(session, 0, sizeof(*session));
    session->socketValue = (intptr_t)-1;
    session->playerId = -1;
}

void NetSessionDisconnect(NetSession *session)
{
    if (session == NULL) return;
    closeSessionSocket(session);
    session->inputSequence = 0;
    session->inputX = 0;
    session->inputY = 0;
    session->moveSpeed = 190.0f;
    session->sendTimer = 0.0f;
}

bool NetSessionConnect(NetSession *session, const char *host, int port,
                       const char *playerName, char *error, size_t errorCapacity)
{
    struct addrinfo hints;
    struct addrinfo *addresses = NULL;
    struct addrinfo *address;
    NetSocket connectedSocket = NET_INVALID_SOCKET;
    char portText[8];
    char safeName[NET_SESSION_NAME_LENGTH + 1];

    if (session == NULL) {
        setError(error, errorCapacity, "Invalid network session");
        return false;
    }
    NetSessionDisconnect(session);
    session->lastError[0] = '\0';

    if (host == NULL || host[0] == '\0' || port < 1 || port > 65535) {
        setError(error, errorCapacity, "Invalid server address or port");
        return false;
    }
    if (!ensureSocketStartup()) {
        setError(error, errorCapacity, "Socket initialization failed");
        return false;
    }

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    (void)snprintf(portText, sizeof(portText), "%d", port);
    if (getaddrinfo(host, portText, &hints, &addresses) != 0 ||
        addresses == NULL) {
        setError(error, errorCapacity, "Could not resolve server address");
        return false;
    }

    for (address = addresses; address != NULL; address = address->ai_next) {
        connectedSocket = socket(address->ai_family,
                                 address->ai_socktype,
                                 address->ai_protocol);
        if (connectedSocket == NET_INVALID_SOCKET) continue;
        if (!setNonBlocking(connectedSocket) ||
            !connectWithTimeout(connectedSocket, address->ai_addr,
                                (NetSockLen)address->ai_addrlen, 2500)) {
            net_close(connectedSocket);
            connectedSocket = NET_INVALID_SOCKET;
            continue;
        }
        break;
    }
    freeaddrinfo(addresses);

    if (connectedSocket == NET_INVALID_SOCKET) {
        setError(error, errorCapacity, "Server is unavailable");
        return false;
    }

    (void)setNoDelay(connectedSocket);
    session->socketValue = (intptr_t)connectedSocket;
    session->connected = 1;
    session->ready = 0;
    session->playerId = -1;
    session->inputSequence = 0;
    session->moveSpeed = 190.0f;
    session->sendTimer = 0.0f;
    session->inputLength = 0;
    session->outputLength = 0;
    session->outputOffset = 0;
    session->playerCount = 0;
    session->worldTick = 0;
    session->worldSeed = 0;
    session->playerX = 0.0f;
    session->playerY = 0.0f;
    session->lastError[0] = '\0';

    sanitizeName(playerName, safeName);
    {
        char hello[96];
        (void)snprintf(hello, sizeof(hello), "HELLO|%d|%s\n",
                       NET_PROTOCOL_VERSION, safeName);
        if (!appendOutput(session, hello) || !flushOutput(session)) {
            setError(error, errorCapacity, "Could not send join request");
            NetSessionDisconnect(session);
            return false;
        }
    }
    return true;
}

void NetSessionSetInput(NetSession *session, int dx, int dy)
{
    if (session == NULL) return;
    session->inputX = dx < -1 ? -1 : dx > 1 ? 1 : dx;
    session->inputY = dy < -1 ? -1 : dy > 1 ? 1 : dy;
}

void NetSessionSetMoveSpeed(NetSession *session, float moveSpeed)
{
    if (session == NULL || !isfinite(moveSpeed)) return;
    if (moveSpeed < 80.0f) moveSpeed = 80.0f;
    if (moveSpeed > 320.0f) moveSpeed = 320.0f;
    session->moveSpeed = moveSpeed;
}

static int sendInput(NetSession *session)
{
    char line[96];
    const int sequence = ++session->inputSequence;
    const int length = snprintf(line, sizeof(line), "INPUT|%d|%d|%d|%d|%.2f\n",
        NET_PROTOCOL_VERSION, sequence, session->inputX, session->inputY,
        session->moveSpeed);
    if (length < 0 || (size_t)length >= sizeof(line)) return 0;
    return appendOutput(session, line) && flushOutput(session);
}

void NetSessionUpdate(NetSession *session, float deltaSeconds)
{
    NetSocket socketValue;
    char received[2048];
    int amount;

    if (session == NULL || !session->connected) return;
    socketValue = getSocket(session);

    if (!flushOutput(session)) {
        setSessionError(session, "Network send failed");
        closeSessionSocket(session);
        return;
    }

    for (;;) {
        amount = socketReceive(socketValue, received, sizeof(received));
        if (amount > 0) {
            size_t offset = 0;
            if (session->inputLength + (size_t)amount >=
                sizeof(session->inputBuffer)) {
                setSessionError(session, "Server sent an oversized message");
                closeSessionSocket(session);
                return;
            }
            memcpy(session->inputBuffer + session->inputLength,
                   received, (size_t)amount);
            session->inputLength += (size_t)amount;
            session->inputBuffer[session->inputLength] = '\0';

            while (offset < session->inputLength) {
                char *newline = memchr(session->inputBuffer + offset, '\n',
                                       session->inputLength - offset);
                size_t lineLength;
                char *line;
                if (newline == NULL) break;
                lineLength = (size_t)(newline -
                    (session->inputBuffer + offset));
                if (lineLength > NET_MAX_LINE) {
                    setSessionError(session, "Server line is too long");
                    closeSessionSocket(session);
                    return;
                }
                session->inputBuffer[offset + lineLength] = '\0';
                line = session->inputBuffer + offset;
                if (lineLength > 0 && line[lineLength - 1] == '\r') {
                    line[lineLength - 1] = '\0';
                }
                if (!processLine(session, line)) {
                    if (session->lastError[0] == '\0') {
                        setSessionError(session, "Invalid server response");
                    }
                    closeSessionSocket(session);
                    return;
                }
                offset += lineLength + 1;
            }

            if (offset > 0) {
                const size_t remaining = session->inputLength - offset;
                memmove(session->inputBuffer,
                        session->inputBuffer + offset, remaining);
                session->inputLength = remaining;
                session->inputBuffer[remaining] = '\0';
            }
            continue;
        }

        if (amount == 0) {
            setSessionError(session, "Server closed the connection");
            closeSessionSocket(session);
            return;
        }
        if (NET_INTERRUPTED(net_error())) continue;
        if (!NET_WOULD_BLOCK(net_error())) {
            setSessionError(session, "Network receive failed");
            closeSessionSocket(session);
            return;
        }
        break;
    }

    if (!session->ready) return;
    if (deltaSeconds < 0.0f) deltaSeconds = 0.0f;
    if (deltaSeconds > 0.25f) deltaSeconds = 0.25f;
    session->sendTimer += deltaSeconds;

    if (session->sendTimer >= 0.05f) {
        session->sendTimer = fmodf(session->sendTimer, 0.05f);
        if (!sendInput(session)) {
            setSessionError(session, "Could not send player input");
            closeSessionSocket(session);
        }
    }
}

bool NetSessionIsConnected(const NetSession *session)
{
    return session != NULL && session->connected != 0;
}

bool NetSessionIsReady(const NetSession *session)
{
    return session != NULL && session->connected != 0 &&
           session->ready != 0;
}

const NetRemotePlayer *NetSessionPlayers(const NetSession *session, int *count)
{
    if (count != NULL) *count = session != NULL ? session->playerCount : 0;
    return session != NULL ? session->players : NULL;
}

const char *NetSessionLastError(const NetSession *session)
{
    return session != NULL ? session->lastError : "";
}

void NetSessionClearError(NetSession *session)
{
    if (session == NULL) return;
    session->lastError[0] = '\0';
}

int NetDiscoverServers(NetDiscoveredServer *servers, int capacity,
                       int discoveryPort, int durationMilliseconds)
{
    NetSocket socketValue;
    struct sockaddr_in localAddress;
    struct sockaddr_in broadcastAddress;
    const char request[] = "NBAPP_DISCOVER|1";
    const uint64_t deadlineBase = monotonicMilliseconds();
    const uint64_t duration = (uint64_t)(durationMilliseconds < 250 ? 250 :
                                  durationMilliseconds > 8000 ? 8000 :
                                  durationMilliseconds);
    int serverCount = 0;

    if (servers == NULL || capacity <= 0 || discoveryPort < 1 ||
        discoveryPort > 65535 || !ensureSocketStartup()) return 0;

    socketValue = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socketValue == NET_INVALID_SOCKET) return 0;

    {
        int enabled = 1;
#ifdef _WIN32
        (void)setsockopt(socketValue, SOL_SOCKET, SO_BROADCAST,
                         (const char *)&enabled, (int)sizeof(enabled));
#else
        (void)setsockopt(socketValue, SOL_SOCKET, SO_BROADCAST,
                         &enabled, (socklen_t)sizeof(enabled));
#endif
    }

    memset(&localAddress, 0, sizeof(localAddress));
    localAddress.sin_family = AF_INET;
    localAddress.sin_addr.s_addr = htonl(INADDR_ANY);
    localAddress.sin_port = 0;
    if (bind(socketValue, (struct sockaddr *)&localAddress,
             (NetSockLen)sizeof(localAddress)) != 0) {
        net_close(socketValue);
        return 0;
    }

    memset(&broadcastAddress, 0, sizeof(broadcastAddress));
    broadcastAddress.sin_family = AF_INET;
    broadcastAddress.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    broadcastAddress.sin_port = htons((unsigned short)discoveryPort);
    (void)sendto(socketValue, request, (int)(sizeof(request) - 1), 0,
        (struct sockaddr *)&broadcastAddress,
        (NetSockLen)sizeof(broadcastAddress));

    if (!setNonBlocking(socketValue)) {
        net_close(socketValue);
        return 0;
    }

    while (monotonicMilliseconds() - deadlineBase < duration) {
        fd_set readSet;
        struct timeval timeout;
        int selected;

        FD_ZERO(&readSet);
        FD_SET(socketValue, &readSet);
        timeout.tv_sec = 0;
        timeout.tv_usec = 50000;
#ifdef _WIN32
        selected = select(0, &readSet, NULL, NULL, &timeout);
#else
        selected = select(socketValue + 1, &readSet, NULL, NULL, &timeout);
#endif
        if (selected <= 0) continue;

        {
            char packet[256];
            struct sockaddr_in fromAddress;
            NetSockLen fromLength = (NetSockLen)sizeof(fromAddress);
            const int received = (int)recvfrom(socketValue, packet,
                sizeof(packet) - 1, 0,
                (struct sockaddr *)&fromAddress, &fromLength);
            if (received > 0) {
                char *fields[6];
                int fieldCount;
                NetDiscoveredServer server;
                char ip[INET_ADDRSTRLEN];
                packet[received] = '\0';
                fieldCount = splitFields(packet, '|', fields, 6);
                if (fieldCount != 6 ||
                    strcmp(fields[0], "NBAPP_SERVER") != 0 ||
                    strcmp(fields[1], "1") != 0) continue;

                memset(&server, 0, sizeof(server));
                if (!parseInteger(fields[2], &server.port) ||
                    !parseInteger(fields[3], &server.players) ||
                    !parseInteger(fields[4], &server.capacity) ||
                    server.port < 1 || server.port > 65535 ||
                    server.players < 0 || server.players > NET_SESSION_MAX_PLAYERS ||
                    server.capacity < 1 || server.capacity > NET_SESSION_MAX_PLAYERS ||
                    strlen(fields[5]) >= sizeof(server.name)) continue;

                if (inet_ntop(AF_INET, &fromAddress.sin_addr, ip,
                              sizeof(ip)) == NULL) continue;
                (void)snprintf(server.address, sizeof(server.address), "%s", ip);
                (void)snprintf(server.name, sizeof(server.name), "%s", fields[5]);

                {
                    int i;
                    int duplicate = 0;
                    for (i = 0; i < serverCount; ++i) {
                        if (servers[i].port == server.port &&
                            strcmp(servers[i].address, server.address) == 0) {
                            servers[i] = server;
                            duplicate = 1;
                            break;
                        }
                    }
                    if (!duplicate && serverCount < capacity) {
                        servers[serverCount++] = server;
                    }
                }
            }
        }
    }

    net_close(socketValue);
    return serverCount;
}
