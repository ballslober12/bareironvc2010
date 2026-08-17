#ifndef H_GLOBALS
#define H_GLOBALS

#include <stdint.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

// Windows compatibility - define ssize_t for POSIX compatibility
#ifdef _WIN32
#ifndef ssize_t
typedef SSIZE_T ssize_t;
#endif
#endif

#define true 1
#define false 0

// TCP port
#define PORT 6767

// Maximum players
#define MAX_PLAYERS 16
#define MAX_MOBS MAX_PLAYERS
#define MOB_DESPAWN_DISTANCE 256

// Game mode
#define GAMEMODE 1
#define VIEW_DISTANCE 67

// Tick interval
#define TIME_BETWEEN_TICKS 1000000
#define TICKS_PER_SECOND ((float)1000000 / TIME_BETWEEN_TICKS)

// World seed
#define INITIAL_WORLD_SEED 0xA103DE6C
#define INITIAL_RNG_SEED 0xE2B9419

// Chunk size
#define CHUNK_SIZE 8
#define TERRAIN_BASE_HEIGHT 60
#define CAVE_BASE_DEPTH 24

// Biome size
#define BIOME_SIZE (CHUNK_SIZE * 8)
#define BIOME_RADIUS (BIOME_SIZE / 2)

// Visited history
#define VISITED_HISTORY 4

// Block changes
#define MAX_BLOCK_CHANGES 20000

// Network timeout
#define NETWORK_TIMEOUT_TIME 15000000
#define MAX_RECV_BUF_LEN 256

// Features
#define SEND_BRAND
#define BROADCAST_ALL_MOVEMENT
// #define SCALE_MOVEMENT_UPDATES_TO_PLAYER_COUNT
#define DO_FLUID_FLOW
#define ALLOW_CHESTS
// #define ENABLE_PLAYER_FLIGHT
// #define ENABLE_PICKUP_ANIMATION
#define ENABLE_CACTUS_DAMAGE
// #define DEV_LOG_UNKNOWN_PACKETS
// #define DEV_LOG_LENGTH_DISCREPANCY
// #define DEV_LOG_CHUNK_GENERATION
// #define DEV_ENABLE_BEEF_DUMPS

#define STATE_NONE 0
#define STATE_STATUS 1
#define STATE_LOGIN 2
#define STATE_TRANSFER 3
#define STATE_CONFIGURATION 4
#define STATE_PLAY 5

// Function declarations
int64_t get_program_time();
void task_yield();

extern ssize_t recv_count;
extern uint8_t recv_buffer[MAX_RECV_BUF_LEN];

extern uint32_t world_seed;
extern uint32_t rng_seed;

extern uint16_t world_time;
extern uint32_t server_ticks;

extern char motd[];
extern uint8_t motd_len;

#ifdef SEND_BRAND
extern char brand[];
extern uint8_t brand_len;
#endif

extern uint16_t client_count;

#pragma pack(push, 1)

typedef struct {
    short x;
    short z;
    uint8_t y;
    uint8_t block;
} BlockChange;

typedef struct {
    uint8_t uuid[16];
    char name[16];
    int client_fd;
    short x;
    uint8_t y;
    short z;
    short visited_x[VISITED_HISTORY];
    short visited_z[VISITED_HISTORY];
    #ifdef SCALE_MOVEMENT_UPDATES_TO_PLAYER_COUNT
    uint16_t packets_since_update;
    #endif
    int8_t yaw;
    int8_t pitch;
    uint8_t grounded_y;
    uint8_t health;
    uint8_t hunger;
    uint16_t saturation;
    uint8_t hotbar;
    uint16_t inventory_items[41];
    uint16_t craft_items[9];
    uint8_t inventory_count[41];
    uint8_t craft_count[9];
    uint16_t flagval_16;
    uint8_t flagval_8;
    uint8_t flags;
} PlayerData;

typedef struct {
    uint8_t type;
    short x;
    uint8_t y;
    short z;
    uint8_t data;
} MobData;

#pragma pack(pop)

typedef struct {
    uint8_t index;
    int type;
    union {
        uint8_t byte;
        int pose;
    } value;
} EntityData;

extern BlockChange block_changes[MAX_BLOCK_CHANGES];
extern int block_changes_count;

extern PlayerData player_data[MAX_PLAYERS];
extern int player_data_count;

extern MobData mob_data[MAX_MOBS];

extern int client_states[MAX_PLAYERS * 2];

#endif