#include "StdAfx.h"
#include "globals.h"
#include "tools.h"

ssize_t recv_count;
uint8_t recv_buffer[MAX_RECV_BUF_LEN] = {0};

uint32_t world_seed = INITIAL_WORLD_SEED;
uint32_t rng_seed = INITIAL_RNG_SEED;

uint16_t world_time = 0;
uint32_t server_ticks = 0;

char motd[] = { "A bareiron server" };
uint8_t motd_len = sizeof(motd) - 1;

#ifdef SEND_BRAND
char brand[] = { "bareiron" };
uint8_t brand_len = sizeof(brand) - 1;
#endif

uint16_t client_count = 0;

BlockChange block_changes[MAX_BLOCK_CHANGES];
int block_changes_count = 0;

PlayerData player_data[MAX_PLAYERS];
int player_data_count = 0;

MobData mob_data[MAX_MOBS];

int client_states[MAX_PLAYERS * 2];

static int64_t last_yield = 0;

void task_yield() {
    int64_t time_now = get_program_time();
    if (time_now - last_yield < 1000000) return;
    Sleep(1);
    last_yield = time_now;
}