#include "dungeon_puzzle.h"

#include <stddef.h>

#define PUZZLE_EMITTER_X 21
#define PUZZLE_EMITTER_Y 11
#define PUZZLE_RECEIVER_X 29
#define PUZZLE_RECEIVER_Y 14
#define PUZZLE_MIRROR_X 25
#define PUZZLE_MIRROR0_Y 11
#define PUZZLE_MIRROR1_Y 14

static Vector2 tileCenter(int x, int y, float tileSize)
{
    return (Vector2){
        ((float)x + 0.5f) * tileSize,
        ((float)y + 0.5f) * tileSize
    };
}

static float distanceSquared(Vector2 a, Vector2 b)
{
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    return dx * dx + dy * dy;
}

static Vector2 mirrorPosition(int index, float tileSize)
{
    return tileCenter(PUZZLE_MIRROR_X,
                      index == 0 ? PUZZLE_MIRROR0_Y : PUZZLE_MIRROR1_Y,
                      tileSize);
}

bool DungeonPuzzleTrace(const DungeonPuzzle *puzzle, float tileSize,
                        Vector2 *segmentStarts, Vector2 *segmentEnds,
                        int segmentCapacity, int *segmentCount)
{
    static const int directionX[4] = {1, 0, -1, 0};
    static const int directionY[4] = {0, 1, 0, -1};
    bool visited[DUNGEON_PUZZLE_MIRRORS][4] = {{false, false, false, false},
                                                {false, false, false, false}};
    int x = PUZZLE_EMITTER_X;
    int y = PUZZLE_EMITTER_Y;
    int direction = 0;
    int count = 0;
    int step;
    Vector2 previous = tileCenter(x, y, tileSize);
    bool solved = false;

    if (segmentCount != NULL) *segmentCount = 0;
    if (puzzle == NULL || tileSize <= 0.0f) return false;

    for (step = 0; step < 48; ++step) {
        int mirror = -1;
        Vector2 current;

        x += directionX[direction];
        y += directionY[direction];
        current = tileCenter(x, y, tileSize);

        if (x == PUZZLE_RECEIVER_X && y == PUZZLE_RECEIVER_Y) {
            if (count < segmentCapacity && segmentStarts != NULL &&
                segmentEnds != NULL) {
                segmentStarts[count] = previous;
                segmentEnds[count] = current;
            }
            ++count;
            solved = true;
            break;
        }

        if (x == PUZZLE_MIRROR_X && y == PUZZLE_MIRROR0_Y) mirror = 0;
        else if (x == PUZZLE_MIRROR_X && y == PUZZLE_MIRROR1_Y) mirror = 1;

        if (mirror >= 0) {
            if (visited[mirror][direction]) {
                if (count < segmentCapacity && segmentStarts != NULL &&
                    segmentEnds != NULL) {
                    segmentStarts[count] = previous;
                    segmentEnds[count] = current;
                }
                ++count;
                break;
            }

            if (count < segmentCapacity && segmentStarts != NULL &&
                segmentEnds != NULL) {
                segmentStarts[count] = previous;
                segmentEnds[count] = current;
            }
            ++count;
            visited[mirror][direction] = true;

            if ((puzzle->mirrorState[mirror] & 1u) == 0u) {
                direction = (3 - direction + 4) % 4;
            } else {
                direction = (1 - direction + 4) % 4;
            }
            previous = current;
            continue;
        }

        if (x < 20 || x > 32 || y < 6 || y > 16) {
            if (count < segmentCapacity && segmentStarts != NULL &&
                segmentEnds != NULL) {
                segmentStarts[count] = previous;
                segmentEnds[count] = current;
            }
            ++count;
            break;
        }
    }

    if (segmentCount != NULL) {
        *segmentCount = count < segmentCapacity ? count : segmentCapacity;
    }
    return solved;
}

void DungeonPuzzleInit(DungeonPuzzle *puzzle)
{
    if (puzzle == NULL) return;
    puzzle->mirrorState[0] = 0u;
    puzzle->mirrorState[1] = 0u;
    puzzle->solved = false;
}

void DungeonPuzzleSetState(DungeonPuzzle *puzzle, uint8_t first, uint8_t second)
{
    if (puzzle == NULL) return;
    puzzle->mirrorState[0] = first & 1u;
    puzzle->mirrorState[1] = second & 1u;
    puzzle->solved = DungeonPuzzleTrace(puzzle, 48.0f, NULL, NULL, 0, NULL);
}

int DungeonPuzzleMirrorAt(const DungeonPuzzle *puzzle, Vector2 worldPosition,
                          float tileSize, float interactionRadius)
{
    int i;
    int nearest = -1;
    float nearestDistance = interactionRadius * interactionRadius;

    if (puzzle == NULL || tileSize <= 0.0f || interactionRadius < 0.0f) {
        return -1;
    }

    for (i = 0; i < DUNGEON_PUZZLE_MIRRORS; ++i) {
        const float distance = distanceSquared(
            worldPosition, mirrorPosition(i, tileSize));
        if (distance <= nearestDistance) {
            nearestDistance = distance;
            nearest = i;
        }
    }
    return nearest;
}

bool DungeonPuzzleRotateAt(DungeonPuzzle *puzzle, Vector2 worldPosition,
                           float tileSize, float interactionRadius)
{
    const int mirror = DungeonPuzzleMirrorAt(
        puzzle, worldPosition, tileSize, interactionRadius);

    if (puzzle == NULL || mirror < 0 || puzzle->solved) return false;

    puzzle->mirrorState[mirror] ^= 1u;
    puzzle->solved = DungeonPuzzleTrace(puzzle, tileSize, NULL, NULL, 0, NULL);
    return true;
}

void DungeonPuzzleDraw(const DungeonPuzzle *puzzle, float tileSize)
{
    Vector2 starts[4];
    Vector2 ends[4];
    int segmentCount = 0;
    int i;
    const Color beamOuter = puzzle != NULL && puzzle->solved ?
        (Color){111, 157, 125, 125} : (Color){119, 153, 165, 105};
    const Color beamInner = puzzle != NULL && puzzle->solved ?
        (Color){196, 220, 184, 235} : (Color){190, 211, 218, 210};
    const Vector2 emitter = tileCenter(PUZZLE_EMITTER_X, PUZZLE_EMITTER_Y,
                                       tileSize);
    const Vector2 receiver = tileCenter(PUZZLE_RECEIVER_X, PUZZLE_RECEIVER_Y,
                                        tileSize);

    if (puzzle == NULL || tileSize <= 0.0f) return;

    (void)DungeonPuzzleTrace(puzzle, tileSize, starts, ends, 4, &segmentCount);
    for (i = 0; i < segmentCount; ++i) {
        DrawLineEx(starts[i], ends[i], 7.0f, beamOuter);
        DrawLineEx(starts[i], ends[i], 2.0f, beamInner);
    }

    DrawCircleV(emitter, 15.0f, (Color){42, 54, 57, 255});
    DrawCircleLines((int)emitter.x, (int)emitter.y, 13.0f,
                    (Color){119, 150, 157, 255});
    DrawCircleV(emitter, 6.0f, (Color){171, 205, 211, 255});
    DrawCircleV(emitter, 2.5f, (Color){231, 238, 225, 255});

    for (i = 0; i < DUNGEON_PUZZLE_MIRRORS; ++i) {
        const Vector2 position = mirrorPosition(i, tileSize);
        const bool backslash = puzzle->mirrorState[i] != 0u;
        const Vector2 from = {
            position.x - 12.0f,
            position.y + (backslash ? -12.0f : 12.0f)
        };
        const Vector2 to = {
            position.x + 12.0f,
            position.y + (backslash ? 12.0f : -12.0f)
        };

        DrawRectangle((int)(position.x - 14.0f), (int)(position.y - 14.0f),
                      28, 28, (Color){48, 52, 50, 255});
        DrawRectangleLines((int)(position.x - 14.0f),
                           (int)(position.y - 14.0f), 28, 28,
                           (Color){119, 127, 116, 255});
        DrawLineEx(from, to, 7.0f, (Color){44, 58, 61, 255});
        DrawLineEx(from, to, 3.0f, (Color){188, 207, 204, 255});
        DrawCircleV(position, 2.5f, (Color){224, 230, 215, 255});
    }

    DrawCircleV(receiver, 14.0f, (Color){44, 49, 45, 255});
    DrawCircleLines((int)receiver.x, (int)receiver.y, 13.0f,
                    puzzle->solved ? (Color){159, 192, 139, 255} :
                                     (Color){111, 119, 108, 255});
    DrawTriangle(
        (Vector2){receiver.x, receiver.y - 8.0f},
        (Vector2){receiver.x + 7.0f, receiver.y + 5.0f},
        (Vector2){receiver.x - 7.0f, receiver.y + 5.0f},
        puzzle->solved ? (Color){176, 210, 150, 255} :
                         (Color){107, 129, 128, 255});
}
