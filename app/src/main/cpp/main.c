#include "raymob.h"
#include "game.h"

int main(void)
{
    Game game;

    SetConfigFlags(FLAG_VSYNC_HINT);
    InitWindow(0, 0, "");
    SetExitKey(KEY_NULL);
    SetTargetFPS(60);

    GameInit(&game);

    while (!WindowShouldClose()) {
        GameUpdate(&game, GetFrameTime());
        GameDraw(&game);
    }

    GameShutdown(&game);
    CloseWindow();
    return 0;
}
