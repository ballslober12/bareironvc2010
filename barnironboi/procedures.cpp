// procedures.cpp - Complete file with all implementations
#include "StdAfx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "globals.h"
#include "tools.h"
#include "varnum.h"
#include "packets.h"
#include "registries.h"
#include "worldgen.h"
#include "structures.h"
#include "serialize.h"
#include "procedures.h"

// Function prototypes for functions used before definition
uint8_t getItemDefensePoints(uint16_t item);
uint8_t getPlayerDefensePoints(PlayerData* player);
uint8_t getArmorItemSlot(uint16_t item);
uint8_t handlePlayerEating(PlayerData* player, uint8_t just_check);
void handleFluidMovement(short x, uint8_t y, short z, uint8_t fluid, uint8_t block);
#ifdef ENABLE_PICKUP_ANIMATION
void playPickupAnimation(PlayerData* player, uint16_t item, double x, double y, double z);
#endif


// Client state management
void setClientState(int client_fd, int new_state) {
    for (int i = 0; i < MAX_PLAYERS * 2; i += 2) {
        if (client_states[i] != client_fd) continue;
        client_states[i + 1] = new_state;
        return;
    }
    for (int i = 0; i < MAX_PLAYERS * 2; i += 2) {
        if (client_states[i] != -1) continue;
        client_states[i] = client_fd;
        client_states[i + 1] = new_state;
        return;
    }
}

int getClientState(int client_fd) {
    for (int i = 0; i < MAX_PLAYERS * 2; i += 2) {
        if (client_states[i] != client_fd) continue;
        return client_states[i + 1];
    }
    return STATE_NONE;
}

int getClientIndex(int client_fd) {
    for (int i = 0; i < MAX_PLAYERS * 2; i += 2) {
        if (client_states[i] != client_fd) continue;
        return i;
    }
    return -1;
}

// Player management
void resetPlayerData(PlayerData* player) {
    player->health = 20;
    player->hunger = 20;
    player->saturation = 2500;
    player->x = 8;
    player->z = 8;
    player->y = 80;
    player->flags |= 0x02;
    player->grounded_y = 0;
    for (int i = 0; i < 41; i++) {
        player->inventory_items[i] = 0;
        player->inventory_count[i] = 0;
    }
    for (int i = 0; i < 9; i++) {
        player->craft_items[i] = 0;
        player->craft_count[i] = 0;
    }
    player->flags &= ~0x80;
}

int reservePlayerData(int client_fd, uint8_t* uuid, char* name) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (memcmp(player_data[i].uuid, uuid, 16) == 0) {
            player_data[i].client_fd = client_fd;
            memcpy(player_data[i].name, name, 16);
            player_data[i].flags |= 0x20;
            player_data[i].flagval_16 = 0;
            for (int j = 0; j < VISITED_HISTORY; j++) {
                player_data[i].visited_x[j] = 32767;
                player_data[i].visited_z[j] = 32767;
            }
            return 0;
        }
        uint8_t empty = true;
        for (uint8_t j = 0; j < 16; j++) {
            if (player_data[i].uuid[j] != 0) {
                empty = false;
                break;
            }
        }
        if (empty) {
            if (player_data_count >= MAX_PLAYERS) return 1;
            player_data[i].client_fd = client_fd;
            player_data[i].flags |= 0x20;
            player_data[i].flagval_16 = 0;
            memcpy(player_data[i].uuid, uuid, 16);
            memcpy(player_data[i].name, name, 16);
            resetPlayerData(&player_data[i]);
            player_data_count++;
            return 0;
        }
    }
    return 1;
}

int getPlayerData(int client_fd, PlayerData** output) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (player_data[i].client_fd == client_fd) {
            *output = &player_data[i];
            return 0;
        }
    }
    return 1;
}

PlayerData* getPlayerByName(int start_offset, int end_offset, uint8_t* buffer) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (player_data[i].client_fd == -1) continue;
        int j;
        for (j = start_offset; j < end_offset && j < 256 && buffer[j] != ' '; j++) {
            if (player_data[i].name[j - start_offset] != buffer[j]) break;
        }
        if ((j == end_offset || buffer[j] == ' ') && j < 256) {
            return &player_data[i];
        }
    }
    return NULL;
}

void handlePlayerDisconnect(int client_fd) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (player_data[i].client_fd != client_fd) continue;
        player_data[i].client_fd = -1;
        uint8_t player_name_len = strlen(player_data[i].name);
        strcpy((char*)recv_buffer, player_data[i].name);
        strcpy((char*)recv_buffer + player_name_len, " left the game");
        for (int j = 0; j < MAX_PLAYERS; j++) {
            if (player_data[j].client_fd == client_fd) continue;
            if (player_data[j].flags & 0x20) continue;
            sc_systemChat(player_data[j].client_fd, (char*)recv_buffer, 14 + player_name_len);
            sc_removeEntity(player_data[j].client_fd, client_fd);
        }
        break;
    }
    for (int i = 0; i < MAX_PLAYERS * 2; i += 2) {
        if (client_states[i] == client_fd) {
            client_states[i] = -1;
            return;
        }
    }
}

void handlePlayerJoin(PlayerData* player) {
    uint8_t player_name_len = strlen(player->name);
    strcpy((char*)recv_buffer, player->name);
    strcpy((char*)recv_buffer + player_name_len, " joined the game");

    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (player_data[i].client_fd == -1) continue;
        sc_systemChat(player_data[i].client_fd, (char*)recv_buffer, 16 + player_name_len);
        sc_playerInfoUpdateAddPlayer(player_data[i].client_fd, *player);
        if (player_data[i].client_fd != player->client_fd) {
            sc_spawnEntityPlayer(player_data[i].client_fd, *player);
        }
    }

    player->flags &= ~0x20;
    player->flagval_16 = 0;
}

void disconnectClient(int* client_fd, int cause) {
    if (*client_fd == -1) return;
    client_count--;
    setClientState(*client_fd, STATE_NONE);
    handlePlayerDisconnect(*client_fd);
    closesocket(*client_fd);
    printf("Disconnected client %d, cause: %d, errno: %d\n", *client_fd, cause, WSAGetLastError());
    *client_fd = -1;
}

int givePlayerItem(PlayerData* player, uint16_t item, uint8_t count) {
    if (item == 0 || count == 0) return 0;

    uint8_t slot = 255;
    uint8_t stack_size = getItemStackSize(item);

    for (int i = 0; i < 41; i++) {
        if (player->inventory_items[i] == item && player->inventory_count[i] <= stack_size - count) {
            slot = i;
            break;
        }
    }

    if (slot == 255) {
        for (int i = 0; i < 41; i++) {
            if (player->inventory_count[i] == 0) {
                slot = i;
                break;
            }
        }
    }

    if (slot >= 36) return 1;

    player->inventory_items[slot] = item;
    player->inventory_count[slot] += count;
    sc_setContainerSlot(player->client_fd, 0, serverSlotToClientSlot(0, slot), player->inventory_count[slot], item);

    return 0;
}

void spawnPlayer(PlayerData* player) {
    float spawn_x = 8.5f, spawn_y = 80.0f, spawn_z = 8.5f;
    float spawn_yaw = 0.0f, spawn_pitch = 0.0f;

    if (player->flags & 0x02) {
        spawn_y = (float)getHeightAt(8, 8) + 1;
        player->y = (uint8_t)spawn_y;
        player->flags &= ~0x02;
    } else {
        spawn_x = (float)player->x + 0.5;
        spawn_y = player->y;
        spawn_z = (float)player->z + 0.5;
        spawn_yaw = player->yaw * 180 / 127;
        spawn_pitch = player->pitch * 90 / 127;
    }

    sc_synchronizePlayerPosition(player->client_fd, spawn_x, spawn_y, spawn_z, spawn_yaw, spawn_pitch);
    task_yield();

    for (int i = 0; i < 9; i++) {
        player->craft_items[i] = 0;
        player->craft_count[i] = 0;
    }
    player->flags &= ~0x80;

    for (uint8_t i = 0; i < 41; i++) {
        sc_setContainerSlot(player->client_fd, 0, serverSlotToClientSlot(0, i), player->inventory_count[i], player->inventory_items[i]);
    }
    sc_setHeldItem(player->client_fd, player->hotbar);
    sc_setHealth(player->client_fd, player->health, player->hunger, player->saturation);
    sc_updateTime(player->client_fd, world_time);

    #ifdef ENABLE_PLAYER_FLIGHT
    if (GAMEMODE != 1 && GAMEMODE != 3) {
        sc_playerAbilities(player->client_fd, 0x04);
    }
    #endif

    short _x = div_floor(player->x, 16), _z = div_floor(player->z, 16);

    sc_setDefaultSpawnPosition(player->client_fd, 8, 80, 8);
    sc_startWaitingForChunks(player->client_fd);
    sc_setCenterChunk(player->client_fd, _x, _z);
    task_yield();

    sc_chunkDataAndUpdateLight(player->client_fd, _x, _z);
    for (int i = -VIEW_DISTANCE; i <= VIEW_DISTANCE; i++) {
        for (int j = -VIEW_DISTANCE; j <= VIEW_DISTANCE; j++) {
            if (i == 0 && j == 0) continue;
            sc_chunkDataAndUpdateLight(player->client_fd, _x + i, _z + j);
        }
    }
    sc_synchronizePlayerPosition(player->client_fd, spawn_x, spawn_y, spawn_z, spawn_yaw, spawn_pitch);
    task_yield();
}

// Metadata broadcasting
void broadcastPlayerMetadata(PlayerData* player) {
    uint8_t sneaking = (player->flags & 0x04) != 0;
    uint8_t sprinting = (player->flags & 0x08) != 0;

    uint8_t entity_bit_mask = 0;
    if (sneaking) entity_bit_mask |= 0x02;
    if (sprinting) entity_bit_mask |= 0x08;

    int pose = 0;
    if (sneaking) pose = 5;

    EntityData metadata[] = {
        {0, 0, {entity_bit_mask}},
        {6, 21, {pose}}
    };

    for (int i = 0; i < MAX_PLAYERS; i++) {
        PlayerData* other_player = &player_data[i];
        int client_fd = other_player->client_fd;

        if (client_fd == -1) continue;
        if (client_fd == player->client_fd) continue;
        if (other_player->flags & 0x20) continue;

        sc_setEntityMetadata(client_fd, player->client_fd, metadata, 2);
    }
}

void broadcastMobMetadata(int client_fd, int entity_id) {
    int mob_index = -entity_id - 2;
    if (mob_index < 0 || mob_index >= MAX_MOBS) return;
    MobData* mob = &mob_data[mob_index];

    if (mob->type != 106) return;
    if (!((mob->data >> 5) & 1)) return;

    EntityData metadata[1] = {
        {17, 0, {0x10}}
    };

    if (client_fd == -1) {
        for (int i = 0; i < MAX_PLAYERS; i++) {
            PlayerData* player = &player_data[i];
            int fd = player->client_fd;
            if (fd == -1) continue;
            if (player->flags & 0x20) continue;
            sc_setEntityMetadata(fd, entity_id, metadata, 1);
        }
    } else {
        sc_setEntityMetadata(client_fd, entity_id, metadata, 1);
    }
}

// Slot conversion
uint8_t serverSlotToClientSlot(int window_id, uint8_t slot) {
    if (window_id == 0) {
        if (slot < 9) return slot + 36;
        if (slot >= 9 && slot <= 35) return slot;
        if (slot == 40) return 45;
        if (slot >= 36 && slot <= 39) return 44 - slot;
        if (slot >= 41 && slot <= 44) return slot - 40;
    } else if (window_id == 12) {
        if (slot >= 41 && slot <= 49) return slot - 40;
        return serverSlotToClientSlot(0, slot - 1);
    } else if (window_id == 14) {
        if (slot >= 41 && slot <= 43) return slot - 41;
        return serverSlotToClientSlot(0, slot + 6);
    }
    #ifdef ALLOW_CHESTS
    else if (window_id == 2) {
        if (slot <= 26) return 41 + slot;
        if (slot >= 27 && slot <= 62) return clientSlotToServerSlot(0, slot - 18);
    }
    #endif
    return 255;
}

uint8_t clientSlotToServerSlot(int window_id, uint8_t slot) {
    if (window_id == 0) {
        if (slot >= 36 && slot <= 44) return slot - 36;
        if (slot >= 9 && slot <= 35) return slot;
        if (slot == 45) return 40;
        if (slot >= 5 && slot <= 8) return 44 - slot;
        if (slot == 1) return 41;
        if (slot == 2) return 42;
        if (slot == 3) return 44;
        if (slot == 4) return 45;
    } else if (window_id == 12) {
        if (slot >= 1 && slot <= 9) return 40 + slot;
        if (slot >= 10 && slot <= 45) return clientSlotToServerSlot(0, slot - 1);
    } else if (window_id == 14) {
        if (slot <= 2) return 41 + slot;
        if (slot >= 3 && slot <= 38) return clientSlotToServerSlot(0, slot + 6);
    }
    #ifdef ALLOW_CHESTS
    else if (window_id == 2) {
        if (slot <= 26) return 41 + slot;
        if (slot >= 27 && slot <= 62) return clientSlotToServerSlot(0, slot - 18);
    }
    #endif
    return 255;
}

// Block operations
uint8_t getBlockChange(short x, uint8_t y, short z) {
    for (int i = 0; i < block_changes_count; i++) {
        if (block_changes[i].block == 0xFF) continue;
        if (block_changes[i].x == x && block_changes[i].y == y && block_changes[i].z == z) {
            return block_changes[i].block;
        }
        #ifdef ALLOW_CHESTS
        if (block_changes[i].block == B_chest) i += 14;
        #endif
    }
    return 0xFF;
}

void failBlockChange(short x, uint8_t y, short z, uint8_t block) {
    uint8_t before = getBlockAt(x, y, z);
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (player_data[i].client_fd == -1) continue;
        if (player_data[i].flags & 0x20) continue;
        sc_blockUpdate(player_data[i].client_fd, x, y, z, before);
        sc_systemChat(player_data[i].client_fd, "Block changes limit exceeded. Restore original terrain to continue.", 67);
    }
}

uint8_t makeBlockChange(short x, uint8_t y, short z, uint8_t block) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (player_data[i].client_fd == -1) continue;
        if (player_data[i].flags & 0x20) continue;
        sc_blockUpdate(player_data[i].client_fd, x, y, z, block);
    }

    ChunkAnchor anchor = {
        x / CHUNK_SIZE,
        z / CHUNK_SIZE,
        0, 0
    };
    if (x % CHUNK_SIZE < 0) anchor.x--;
    if (z % CHUNK_SIZE < 0) anchor.z--;
    anchor.hash = getChunkHash(anchor.x, anchor.z);
    anchor.biome = getChunkBiome(anchor.x, anchor.z);

    uint8_t is_base_block = block == getTerrainAt(x, y, z, anchor);
    int first_gap = block_changes_count;

    for (int i = 0; i < block_changes_count; i++) {
        if (block_changes[i].block == 0xFF) {
            if (first_gap == block_changes_count) first_gap = i;
            continue;
        }
        if (block_changes[i].x == x && block_changes[i].y == y && block_changes[i].z == z) {
            #ifdef ALLOW_CHESTS
            if (block_changes[i].block == B_chest) {
                for (int j = 1; j < 15; j++) block_changes[i + j].block = 0xFF;
            }
            #endif
            if (is_base_block) block_changes[i].block = 0xFF;
            else {
                #ifdef ALLOW_CHESTS
                if (block == B_chest) {
                    block_changes[i].block = 0xFF;
                    if (first_gap > i) first_gap = i;
                    #ifndef DISK_SYNC_BLOCKS_ON_INTERVAL
                    writeBlockChangesToDisk(i, i);
                    #endif
                    break;
                }
                #endif
                block_changes[i].block = block;
            }
            #ifndef DISK_SYNC_BLOCKS_ON_INTERVAL
            writeBlockChangesToDisk(i, i);
            #endif
            return 0;
        }
    }

    if (is_base_block) return 0;

    #ifdef ALLOW_CHESTS
    if (block == B_chest) {
        int last_real_entry = first_gap - 1;
        for (int i = first_gap; i <= block_changes_count + 15; i++) {
            if (i >= MAX_BLOCK_CHANGES) break;
            if (block_changes[i].block != 0xFF) {
                last_real_entry = i;
                continue;
            }
            if (i - last_real_entry != 15) continue;
            block_changes[last_real_entry + 1].x = x;
            block_changes[last_real_entry + 1].y = y;
            block_changes[last_real_entry + 1].z = z;
            block_changes[last_real_entry + 1].block = block;
            for (int j = 2; j <= 15; j++) {
                block_changes[last_real_entry + j].x = 0;
                block_changes[last_real_entry + j].y = 0;
                block_changes[last_real_entry + j].z = 0;
                block_changes[last_real_entry + j].block = 0;
            }
            if (i >= block_changes_count) {
                block_changes_count = i + 1;
            }
            #ifndef DISK_SYNC_BLOCKS_ON_INTERVAL
            writeBlockChangesToDisk(last_real_entry + 1, last_real_entry + 15);
            #endif
            return 0;
        }
        failBlockChange(x, y, z, block);
        return 1;
    }
    #endif

    if (first_gap == MAX_BLOCK_CHANGES) {
        failBlockChange(x, y, z, block);
        return 1;
    }

    block_changes[first_gap].x = x;
    block_changes[first_gap].y = y;
    block_changes[first_gap].z = z;
    block_changes[first_gap].block = block;
    #ifndef DISK_SYNC_BLOCKS_ON_INTERVAL
    writeBlockChangesToDisk(first_gap, first_gap);
    #endif
    if (first_gap == block_changes_count) {
        block_changes_count++;
    }

    return 0;
}

// Block properties
uint8_t isInstantlyMined(PlayerData* player, uint8_t block) {
    uint16_t held_item = player->inventory_items[player->hotbar];

    if (block == B_snow || block == B_snow_block) {
        return (held_item == I_stone_shovel || held_item == I_iron_shovel ||
                held_item == I_diamond_shovel || held_item == I_netherite_shovel ||
                held_item == I_golden_shovel);
    }

    if (block == B_oak_leaves) return held_item == I_shears;

    return (block == B_dead_bush || block == B_short_grass || block == B_torch ||
            block == B_lily_pad || block == B_oak_sapling);
}

uint8_t isColumnBlock(uint8_t block) {
    return (block == B_snow || block == B_moss_carpet || block == B_cactus ||
            block == B_short_grass || block == B_dead_bush || block == B_sand ||
            block == B_torch || block == B_oak_sapling);
}

uint8_t isPassableBlock(uint8_t block) {
    return (block == B_air || (block >= B_water && block < B_water + 8) ||
            (block >= B_lava && block < B_lava + 4) || block == B_snow ||
            block == B_moss_carpet || block == B_short_grass ||
            block == B_dead_bush || block == B_torch);
}

uint8_t isPassableSpawnBlock(uint8_t block) {
    if ((block >= B_water && block < B_water + 8) ||
        (block >= B_lava && block < B_lava + 4)) {
        return 0;
    }
    return isPassableBlock(block);
}

uint8_t isReplaceableBlock(uint8_t block) {
    return (block == B_air || (block >= B_water && block < B_water + 8) ||
            (block >= B_lava && block < B_lava + 4) || block == B_short_grass ||
            block == B_snow);
}

uint8_t isReplaceableFluid(uint8_t block, uint8_t level, uint8_t fluid) {
    if (block >= fluid && block - fluid < 8) {
        return block - fluid > level;
    }
    return isReplaceableBlock(block);
}

uint32_t isCompostItem(uint16_t item) {
    if (item == I_oak_leaves || item == I_short_grass || item == I_wheat_seeds ||
        item == I_oak_sapling || item == I_moss_carpet) {
        return 184070026;
    }
    if (item == I_cactus || item == I_sugar_cane) {
        return 306783378;
    }
    if (item == I_apple || item == I_lily_pad) {
        return 398818392;
    }
    return 0;
}

uint8_t getItemStackSize(uint16_t item) {
    if (item == I_wooden_pickaxe || item == I_stone_pickaxe || item == I_iron_pickaxe ||
        item == I_golden_pickaxe || item == I_diamond_pickaxe || item == I_netherite_pickaxe ||
        item == I_wooden_axe || item == I_stone_axe || item == I_iron_axe ||
        item == I_golden_axe || item == I_diamond_axe || item == I_netherite_axe ||
        item == I_wooden_shovel || item == I_stone_shovel || item == I_iron_shovel ||
        item == I_golden_shovel || item == I_diamond_shovel || item == I_netherite_shovel ||
        item == I_wooden_sword || item == I_stone_sword || item == I_iron_sword ||
        item == I_golden_sword || item == I_diamond_sword || item == I_netherite_sword ||
        item == I_wooden_hoe || item == I_stone_hoe || item == I_iron_hoe ||
        item == I_golden_hoe || item == I_diamond_hoe || item == I_netherite_hoe ||
        item == I_shears) {
        return 1;
    }
    if (item == I_snowball) return 16;
    return 64;
}

// Mining and tools
uint16_t getMiningResult(uint16_t held_item, uint8_t block) {
    switch (block) {
        case B_oak_leaves:
            if (held_item == I_shears) return I_oak_leaves;
            {
                uint32_t r = fast_rand();
                if (r < 21474836) return I_apple;
                if (r < 85899345) return I_stick;
                if (r < 214748364) return I_oak_sapling;
            }
            return 0;

        case B_stone:
        case B_cobblestone:
        case B_stone_slab:
        case B_cobblestone_slab:
        case B_sandstone:
        case B_furnace:
        case B_coal_ore:
        case B_iron_ore:
        case B_iron_block:
        case B_gold_block:
        case B_diamond_block:
        case B_redstone_block:
        case B_coal_block:
            if (held_item != I_wooden_pickaxe && held_item != I_stone_pickaxe &&
                held_item != I_iron_pickaxe && held_item != I_golden_pickaxe &&
                held_item != I_diamond_pickaxe && held_item != I_netherite_pickaxe) {
                return 0;
            }
            break;

        case B_gold_ore:
        case B_redstone_ore:
        case B_diamond_ore:
            if (held_item != I_iron_pickaxe && held_item != I_golden_pickaxe &&
                held_item != I_diamond_pickaxe && held_item != I_netherite_pickaxe) {
                return 0;
            }
            break;

        case B_snow:
            if (held_item != I_wooden_shovel && held_item != I_stone_shovel &&
                held_item != I_iron_shovel && held_item != I_golden_shovel &&
                held_item != I_diamond_shovel && held_item != I_netherite_shovel) {
                return 0;
            }
            break;

        default:
            break;
    }

    return B_to_I[block];
}

void bumpToolDurability(PlayerData* player) {
    uint16_t held_item = player->inventory_items[player->hotbar];
    uint32_t r = fast_rand();

    if (((held_item == I_wooden_pickaxe || held_item == I_wooden_axe || held_item == I_wooden_shovel) && r < 72796055) ||
        ((held_item == I_stone_pickaxe || held_item == I_stone_axe || held_item == I_stone_shovel) && r < 32786009) ||
        ((held_item == I_iron_pickaxe || held_item == I_iron_axe || held_item == I_iron_shovel) && r < 17179869) ||
        ((held_item == I_golden_pickaxe || held_item == I_golden_axe || held_item == I_golden_shovel) && r < 134217728) ||
        ((held_item == I_diamond_pickaxe || held_item == I_diamond_axe || held_item == I_diamond_shovel) && r < 2751420) ||
        ((held_item == I_netherite_pickaxe || held_item == I_netherite_axe || held_item == I_netherite_shovel) && r < 2114705) ||
        (held_item == I_shears && r < 18046081)) {
        player->inventory_items[player->hotbar] = 0;
        player->inventory_count[player->hotbar] = 0;
        sc_entityEvent(player->client_fd, player->client_fd, 47);
        sc_setContainerSlot(player->client_fd, 0, serverSlotToClientSlot(0, player->hotbar), 0, 0);
    }
}

void handlePlayerAction(PlayerData* player, int action, short x, short y, short z) {
    if (action == 3 || action == 4) {
        sc_setContainerSlot(player->client_fd, 0, serverSlotToClientSlot(0, player->hotbar),
                           player->inventory_count[player->hotbar], player->inventory_items[player->hotbar]);
        return;
    }

    if (action == 5) {
        player->flagval_16 = 0;
        player->flags &= ~0x10;
    }

    if (action != 0 && action != 2) return;

    if (action == 0 && GAMEMODE == 1) {
        makeBlockChange(x, y, z, 0);
        return;
    }

    uint8_t block = getBlockAt(x, y, z);

    if (action == 0 && !isInstantlyMined(player, block)) return;

    if (makeBlockChange(x, y, z, 0)) return;

    uint16_t held_item = player->inventory_items[player->hotbar];
    uint16_t item = getMiningResult(held_item, block);
    bumpToolDurability(player);

    if (item) {
        #ifdef ENABLE_PICKUP_ANIMATION
        playPickupAnimation(player, item, x, y, z);
        #endif
        givePlayerItem(player, item, 1);
    }

    uint8_t block_above = getBlockAt(x, y + 1, z);
    #ifdef DO_FLUID_FLOW
    checkFluidUpdate(x, y + 1, z, block_above);
    checkFluidUpdate(x - 1, y, z, getBlockAt(x - 1, y, z));
    checkFluidUpdate(x + 1, y, z, getBlockAt(x + 1, y, z));
    checkFluidUpdate(x, y, z - 1, getBlockAt(x, y, z - 1));
    checkFluidUpdate(x, y, z + 1, getBlockAt(x, y, z + 1));
    #endif

    uint8_t y_offset = 1;
    while (isColumnBlock(block_above)) {
        makeBlockChange(x, y + y_offset, z, 0);
        uint16_t item_drop = getMiningResult(0, block_above);
        if (item_drop) givePlayerItem(player, item_drop, 1);
        y_offset++;
        block_above = getBlockAt(x, y + y_offset, z);
    }
}

void handlePlayerUseItem(PlayerData* player, short x, short y, short z, uint8_t face) {
    uint8_t target = face == 255 ? 0 : getBlockAt(x, y, z);
    uint8_t* count = &player->inventory_count[player->hotbar];
    uint16_t* item = &player->inventory_items[player->hotbar];

    if (!(player->flags & 0x04) && face != 255) {
        if (target == B_crafting_table) {
            sc_openScreen(player->client_fd, 12, "Crafting", 8);
            return;
        } else if (target == B_furnace) {
            sc_openScreen(player->client_fd, 14, "Furnace", 7);
            return;
        } else if (target == B_composter) {
            if (*count == 0) return;
            uint32_t compost_chance = isCompostItem(*item);
            if (compost_chance != 0) {
                if ((*count -= 1) == 0) *item = 0;
                sc_setContainerSlot(player->client_fd, 0, serverSlotToClientSlot(0, player->hotbar), *count, *item);
                if (fast_rand() < compost_chance) {
                    givePlayerItem(player, I_bone_meal, 1);
                }
                return;
            }
        }
        #ifdef ALLOW_CHESTS
        else if (target == B_chest) {
            uint8_t* storage_ptr = NULL;
            for (int i = 0; i < block_changes_count; i++) {
                if (block_changes[i].block != B_chest) continue;
                if (block_changes[i].x != x || block_changes[i].y != y || block_changes[i].z != z) continue;
                storage_ptr = (uint8_t*)(&block_changes[i + 1]);
                break;
            }
            if (storage_ptr == NULL) return;
            memcpy(player->craft_items, &storage_ptr, sizeof(storage_ptr));
            player->flags |= 0x80;
            sc_openScreen(player->client_fd, 2, "Chest", 5);
            for (int i = 0; i < 27; i++) {
                uint16_t item_data;
                uint8_t count_data;
                memcpy(&item_data, storage_ptr + i * 3, 2);
                memcpy(&count_data, storage_ptr + i * 3 + 2, 1);
                sc_setContainerSlot(player->client_fd, 2, i, count_data, item_data);
            }
            return;
        }
        #endif
    }

    if (*count == 0) return;

    if (*item == I_bone_meal) {
        uint8_t target_below = getBlockAt(x, y - 1, z);
        if (target == B_oak_sapling) {
            if ((*count -= 1) == 0) *item = 0;
            sc_setContainerSlot(player->client_fd, 0, serverSlotToClientSlot(0, player->hotbar), *count, *item);
            if (target_below == B_dirt || target_below == B_grass_block ||
                target_below == B_snowy_grass_block || target_below == B_mud) {
                if ((fast_rand() & 3) == 0) placeTreeStructure(x, y, z);
            }
        }
    } else if (handlePlayerEating(player, true)) {
        player->flagval_16 = 0;
        player->flags |= 0x10;
    } else if (getItemDefensePoints(*item) != 0) {
        if (face != 255) return;
        uint8_t slot = getArmorItemSlot(*item);
        uint16_t prev_item = player->inventory_items[slot];
        player->inventory_items[slot] = *item;
        player->inventory_count[slot] = 1;
        player->inventory_items[player->hotbar] = prev_item;
        player->inventory_count[player->hotbar] = 1;
        sc_setContainerSlot(player->client_fd, -2, serverSlotToClientSlot(0, slot), 1, *item);
        sc_setContainerSlot(player->client_fd, -2, serverSlotToClientSlot(0, player->hotbar), 1, prev_item);
        return;
    }

    if (face == 255) return;

    uint8_t block = I_to_B(*item);
    if (block == 0) return;

    switch (face) {
        case 0: y -= 1; break;
        case 1: y += 1; break;
        case 2: z -= 1; break;
        case 3: z += 1; break;
        case 4: x -= 1; break;
        case 5: x += 1; break;
        default: break;
    }

    if (!( !isPassableBlock(block) &&
           x == player->x && (y == player->y || y == player->y + 1) && z == player->z) &&
        isReplaceableBlock(getBlockAt(x, y, z)) &&
        (!isColumnBlock(block) || getBlockAt(x, y - 1, z) != B_air)) {
        if (makeBlockChange(x, y, z, block)) return;
        *count -= 1;
        if (*count == 0) *item = 0;
        #ifdef DO_FLUID_FLOW
        checkFluidUpdate(x, y + 1, z, getBlockAt(x, y + 1, z));
        checkFluidUpdate(x - 1, y, z, getBlockAt(x - 1, y, z));
        checkFluidUpdate(x + 1, y, z, getBlockAt(x + 1, y, z));
        checkFluidUpdate(x, y, z - 1, getBlockAt(x, y, z - 1));
        checkFluidUpdate(x, y, z + 1, getBlockAt(x, y, z + 1));
        #endif
    }

    sc_setContainerSlot(player->client_fd, 0, serverSlotToClientSlot(0, player->hotbar), *count, *item);
}

// Fluid
void checkFluidUpdate(short x, uint8_t y, short z, uint8_t block) {
    uint8_t fluid;
    if (block >= B_water && block < B_water + 8) fluid = B_water;
    else if (block >= B_lava && block < B_lava + 4) fluid = B_lava;
    else return;
    handleFluidMovement(x, y, z, fluid, block);
}

// Mobs
void spawnMob(uint8_t type, short x, uint8_t y, short z, uint8_t health) {
    for (int i = 0; i < MAX_MOBS; i++) {
        if (mob_data[i].type != 0) continue;

        mob_data[i].type = type;
        mob_data[i].x = x;
        mob_data[i].y = y;
        mob_data[i].z = z;
        mob_data[i].data = health & 31;

        uint8_t uuid[16];
        uint32_t r = fast_rand();
        memcpy(uuid, &r, 4);
        memcpy(uuid + 4, &i, 4);

        for (int j = 0; j < MAX_PLAYERS; j++) {
            if (player_data[j].client_fd == -1) continue;
            sc_spawnEntity(player_data[j].client_fd, -2 - i, uuid, type,
                          (double)x + 0.5f, y, (double)z + 0.5f,
                          (player_data[j].yaw + 127) & 255, 0);
        }
        break;
    }
}

void interactEntity(int entity_id, int interactor_id) {
    PlayerData* player;
    if (getPlayerData(interactor_id, &player)) return;

    int mob_index = -entity_id - 2;
    if (mob_index < 0 || mob_index >= MAX_MOBS) return;
    MobData* mob = &mob_data[mob_index];

    switch (mob->type) {
        case 106:
            if (player->inventory_items[player->hotbar] != I_shears) return;
            if ((mob->data >> 5) & 1) return;

            mob->data |= 1 << 5;
            bumpToolDurability(player);

            #ifdef ENABLE_PICKUP_ANIMATION
            playPickupAnimation(player, I_white_wool, mob->x, mob->y, mob->z);
            #endif

            uint8_t item_count = 1 + (fast_rand() & 1);
            givePlayerItem(player, I_white_wool, item_count);

            for (int i = 0; i < MAX_PLAYERS; i++) {
                PlayerData* p = &player_data[i];
                int fd = p->client_fd;
                if (fd == -1) continue;
                if (p->flags & 0x20) continue;
                sc_entityAnimation(fd, interactor_id, 0);
            }

            broadcastMobMetadata(-1, entity_id);
            break;
    }
}

void hurtEntity(int entity_id, int attacker_id, uint8_t damage_type, uint8_t damage) {
    if (attacker_id > 0) {
        PlayerData* player;
        if (getPlayerData(attacker_id, &player)) return;

        if (player->flags & 0x01) return;

        uint16_t held_item = player->inventory_items[player->hotbar];
        if (held_item == I_wooden_sword) damage *= 4;
        else if (held_item == I_golden_sword) damage *= 4;
        else if (held_item == I_stone_sword) damage *= 5;
        else if (held_item == I_iron_sword) damage *= 6;
        else if (held_item == I_diamond_sword) damage *= 7;
        else if (held_item == I_netherite_sword) damage *= 8;

        player->flags |= 0x01;
        player->flagval_8 = 0;
    }

    uint8_t entity_died = false;

    if (entity_id > 0) {
        PlayerData* player;
        if (getPlayerData(entity_id, &player)) return;
        if (player->health == 0) return;

        uint8_t defense = getPlayerDefensePoints(player);
        uint8_t effective_damage = damage * (256 - defense * 10) / 256;

        if (player->health <= effective_damage) {
            player->health = 0;
            entity_died = true;

            uint8_t player_name_len = strlen(player->name);
            strcpy((char*)recv_buffer, player->name);

            if (damage_type == D_fall && damage > 8) {
                strcpy((char*)recv_buffer + player_name_len, " fell from a high place");
                recv_buffer[player_name_len + 23] = '\0';
            } else if (damage_type == D_fall) {
                strcpy((char*)recv_buffer + player_name_len, " hit the ground too hard");
                recv_buffer[player_name_len + 24] = '\0';
            } else if (damage_type == D_lava) {
                strcpy((char*)recv_buffer + player_name_len, " tried to swim in lava");
                recv_buffer[player_name_len + 22] = '\0';
            } else if (attacker_id < -1) {
                strcpy((char*)recv_buffer + player_name_len, " was slain by a mob");
                recv_buffer[player_name_len + 19] = '\0';
            } else if (attacker_id > 0) {
                PlayerData* attacker;
                if (getPlayerData(attacker_id, &attacker)) return;
                strcpy((char*)recv_buffer + player_name_len, " was slain by ");
                strcpy((char*)recv_buffer + player_name_len + 14, attacker->name);
                recv_buffer[player_name_len + 14 + strlen(attacker->name)] = '\0';
            } else if (damage_type == D_cactus) {
                strcpy((char*)recv_buffer + player_name_len, " was pricked to death");
                recv_buffer[player_name_len + 21] = '\0';
            } else {
                strcpy((char*)recv_buffer + player_name_len, " died");
                recv_buffer[player_name_len + 5] = '\0';
            }
        } else {
            player->health -= effective_damage;
        }

        sc_setHealth(entity_id, player->health, player->hunger, player->saturation);

    } else {
        int mob_index = -entity_id - 2;
        if (mob_index < 0 || mob_index >= MAX_MOBS) return;
        MobData* mob = &mob_data[mob_index];

        uint8_t mob_health = mob->data & 31;
        if (mob_health == 0) return;

        mob->data |= (3 << 6);

        if (mob_health <= damage) {
            mob->data -= mob_health;
            mob->y = 0;
            entity_died = true;

            if (attacker_id > 0) {
                PlayerData* player;
                if (getPlayerData(attacker_id, &player)) return;
                switch (mob->type) {
                    case 25: givePlayerItem(player, I_chicken, 1); break;
                    case 28: givePlayerItem(player, I_beef, 1 + (fast_rand() % 3)); break;
                    case 95: givePlayerItem(player, I_porkchop, 1 + (fast_rand() % 3)); break;
                    case 106: givePlayerItem(player, I_mutton, 1 + (fast_rand() & 1)); break;
                    case 145: givePlayerItem(player, I_rotten_flesh, (fast_rand() % 3)); break;
                    default: break;
                }
            }
        } else {
            mob->data -= damage;
        }
    }

    for (int i = 0; i < MAX_PLAYERS; i++) {
        int client_fd = player_data[i].client_fd;
        if (client_fd == -1) continue;
        sc_damageEvent(client_fd, entity_id, damage_type);
        if (!entity_died) continue;
        sc_entityEvent(client_fd, entity_id, 3);
        if (entity_id >= 0) {
            sc_systemChat(client_fd, (char*)recv_buffer, strlen((char*)recv_buffer));
        }
    }
}

void handleServerTick(int64_t time_since_last_tick) {
    world_time = (world_time + time_since_last_tick / 50000) % 24000;
    server_ticks++;

    for (int i = 0; i < MAX_PLAYERS; i++) {
        PlayerData* player = &player_data[i];
        if (player->client_fd == -1) continue;
        if (player->flags & 0x20) {
            player->flagval_16++;
            if (player->flagval_16 > (uint16_t)(3 * TICKS_PER_SECOND)) {
                handlePlayerJoin(player);
            } else continue;
        }

        if (player->flags & 0x01) {
            if (player->flagval_8 >= (uint8_t)(0.6f * TICKS_PER_SECOND)) {
                player->flags &= ~0x01;
                player->flagval_8 = 0;
            } else player->flagval_8++;
        }

        if (player->flags & 0x10) {
            if (player->flagval_16 >= (uint16_t)(1.6f * TICKS_PER_SECOND)) {
                handlePlayerEating(&player_data[i], false);
                player->flags &= ~0x10;
                player->flagval_16 = 0;
            } else player->flagval_16++;
        }

        #ifndef BROADCAST_ALL_MOVEMENT
        player->flags &= ~0x40;
        #endif

        if (server_ticks % (uint32_t)TICKS_PER_SECOND != 0) continue;

        sc_keepAlive(player->client_fd);
        sc_updateTime(player->client_fd, world_time);

        uint8_t block = getBlockAt(player->x, player->y, player->z);
        if (block >= B_lava && block < B_lava + 4) {
            hurtEntity(player->client_fd, -1, D_lava, 8);
        }

        #ifdef ENABLE_CACTUS_DAMAGE
        if (block == B_cactus ||
            getBlockAt(player->x + 1, player->y, player->z) == B_cactus ||
            getBlockAt(player->x - 1, player->y, player->z) == B_cactus ||
            getBlockAt(player->x, player->y, player->z + 1) == B_cactus ||
            getBlockAt(player->x, player->y, player->z - 1) == B_cactus) {
            hurtEntity(player->client_fd, -1, D_cactus, 4);
        }
        #endif

        if (player->health >= 20 || player->health == 0) continue;
        if (player->hunger < 18) continue;
        if (player->saturation >= 600) {
            player->saturation -= 600;
            player->health++;
        } else {
            player->hunger--;
            player->health++;
        }
        sc_setHealth(player->client_fd, player->health, player->hunger, player->saturation);
    }

    writeDataToDiskOnInterval();

    if (rng_seed == 0) rng_seed = world_seed;

    for (int i = 0; i < MAX_MOBS; i++) {
        if (mob_data[i].type == 0) continue;
        int entity_id = -2 - i;

        if ((mob_data[i].data & 31) == 0) {
            if (mob_data[i].y < (unsigned int)TICKS_PER_SECOND) {
                mob_data[i].y++;
                continue;
            }
            mob_data[i].type = 0;
            for (int j = 0; j < MAX_PLAYERS; j++) {
                if (player_data[j].client_fd == -1) continue;
                sc_entityEvent(player_data[j].client_fd, entity_id, 60);
                sc_removeEntity(player_data[j].client_fd, entity_id);
            }
            continue;
        }

        uint8_t passive = (mob_data[i].type == 25 || mob_data[i].type == 28 ||
                          mob_data[i].type == 95 || mob_data[i].type == 106);
        uint8_t panic = (mob_data[i].data >> 6) & 3;

        if (!passive && (world_time < 13000 || world_time > 23460) && mob_data[i].y > 48) {
            hurtEntity(entity_id, -1, D_on_fire, 2);
        }

        uint32_t r = fast_rand();

        if (passive) {
            if (panic) {
                if (TICKS_PER_SECOND >= 4) {
                    uint32_t ticks_per_panic = (uint32_t)(TICKS_PER_SECOND / 4);
                    if (server_ticks % ticks_per_panic != 0) continue;
                }
                if (server_ticks % (uint32_t)TICKS_PER_SECOND == 0) {
                    mob_data[i].data -= (1 << 6);
                }
            } else {
                if (r % (4 * (unsigned int)TICKS_PER_SECOND) != 0) continue;
            }
        } else {
            if (server_ticks % (uint32_t)TICKS_PER_SECOND != 0) continue;
        }

        PlayerData* closest_player = &player_data[0];
        uint32_t closest_dist = 2147483647;
        for (int j = 0; j < MAX_PLAYERS; j++) {
            if (player_data[j].client_fd == -1) continue;
            uint16_t curr_dist = abs(mob_data[i].x - player_data[j].x) +
                               abs(mob_data[i].z - player_data[j].z);
            if (curr_dist < closest_dist) {
                closest_dist = curr_dist;
                closest_player = &player_data[j];
            }
        }

        if (closest_dist > MOB_DESPAWN_DISTANCE) {
            mob_data[i].type = 0;
            continue;
        }

        short old_x = mob_data[i].x, old_z = mob_data[i].z;
        uint8_t old_y = mob_data[i].y;

        short new_x = old_x, new_z = old_z;
        uint8_t new_y = old_y, yaw = 0;

        if (passive) {
            if ((r >> 2) & 1) {
                if ((r >> 1) & 1) { new_x += 1; yaw = 192; }
                else { new_x -= 1; yaw = 64; }
            } else {
                if ((r >> 1) & 1) { new_z += 1; yaw = 0; }
                else { new_z -= 1; yaw = 128; }
            }
        } else {
            if (closest_dist < 3 && abs(old_y - closest_player->y) < 2) {
                hurtEntity(closest_player->client_fd, entity_id, D_generic, 6);
                continue;
            }

            if (closest_player->x < old_x) {
                new_x -= 1; yaw = 64;
                if (closest_player->z < old_z) { new_z -= 1; yaw += 32; }
                else if (closest_player->z > old_z) { new_z += 1; yaw -= 32; }
            } else if (closest_player->x > old_x) {
                new_x += 1; yaw = 192;
                if (closest_player->z < old_z) { new_z -= 1; yaw -= 32; }
                else if (closest_player->z > old_z) { new_z += 1; yaw += 32; }
            } else {
                if (closest_player->z < old_z) { new_z -= 1; yaw = 128; }
                else if (closest_player->z > old_z) { new_z += 1; yaw = 0; }
            }
        }

        uint8_t block = getBlockAt(new_x, new_y, new_z);
        uint8_t block_above = getBlockAt(new_x, new_y + 1, new_z);

        if (new_x != old_x && (!isPassableBlock(getBlockAt(new_x, new_y + 1, old_z)) ||
            (!isPassableBlock(getBlockAt(new_x, new_y, old_z)) &&
             !isPassableBlock(getBlockAt(new_x, new_y + 2, old_z))))) {
            new_x = old_x;
            block = getBlockAt(old_x, new_y, new_z);
            block_above = getBlockAt(old_x, new_y + 1, new_z);
        }

        if (new_z != old_z && (!isPassableBlock(getBlockAt(old_x, new_y + 1, new_z)) ||
            (!isPassableBlock(getBlockAt(old_x, new_y, new_z)) &&
             !isPassableBlock(getBlockAt(old_x, new_y + 2, new_z))))) {
            new_z = old_z;
            block = getBlockAt(new_x, new_y, old_z);
            block_above = getBlockAt(new_x, new_y + 1, old_z);
        }

        if (new_x != old_x && new_z != old_z && (!isPassableBlock(block_above) ||
            (!isPassableBlock(block) && !isPassableBlock(getBlockAt(new_x, new_y + 2, new_z))))) {
            int dist_x = abs(old_x - closest_player->x);
            int dist_z = abs(old_z - closest_player->z);
            if (dist_x < dist_z) new_z = old_z;
            else new_x = old_x;
            block = getBlockAt(new_x, new_y, new_z);
        }

        if (!isPassableBlock(block)) new_y += 1;
        else if (isPassableBlock(getBlockAt(new_x, new_y - 1, new_z))) new_y -= 1;

        if (new_x == mob_data[i].x && new_z == old_z && new_y == old_y) continue;

        uint8_t colliding = false;
        for (int j = 0; j < MAX_MOBS; j++) {
            if (j == i) continue;
            if (mob_data[j].type == 0) continue;
            if (mob_data[j].x == new_x && mob_data[j].z == new_z &&
                abs((int)mob_data[j].y - (int)new_y) < 2) {
                colliding = true;
                break;
            }
        }
        if (colliding) continue;

        if ((block >= B_lava && block < B_lava + 4) ||
            (block_above >= B_lava && block_above < B_lava + 4)) {
            hurtEntity(entity_id, -1, D_lava, 8);
        }

        mob_data[i].x = new_x;
        mob_data[i].y = new_y;
        mob_data[i].z = new_z;

        yaw += ((r >> 7) & 31) - 16;

        for (int j = 0; j < MAX_PLAYERS; j++) {
            if (player_data[j].client_fd == -1) continue;
            sc_teleportEntity(player_data[j].client_fd, entity_id,
                             (double)new_x + 0.5, new_y, (double)new_z + 0.5,
                             yaw * 360 / 256, 0);
            sc_setHeadRotation(player_data[j].client_fd, entity_id, yaw);
        }
    }
}

#ifdef ALLOW_CHESTS
void broadcastChestUpdate(int origin_fd, uint8_t* storage_ptr, uint16_t item, uint8_t count, uint8_t slot) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (player_data[i].client_fd == -1) continue;
        if (player_data[i].flags & 0x20) continue;
        if (memcmp(player_data[i].craft_items, &storage_ptr, sizeof(storage_ptr)) != 0) continue;
        sc_setContainerSlot(player_data[i].client_fd, 2, slot, count, item);
    }

    #ifndef DISK_SYNC_BLOCKS_ON_INTERVAL
    writeChestChangesToDisk(storage_ptr, slot);
    #endif
}
#endif

// Entity data serialization
ssize_t writeEntityData(int client_fd, EntityData* data) {
    writeByte(client_fd, data->index);
    writeVarInt(client_fd, data->type);

    switch (data->type) {
        case 0: return writeByte(client_fd, data->value.byte);
        case 21: writeVarInt(client_fd, data->value.pose); return 0;
        default: return -1;
    }
}

int sizeEntityData(EntityData* data) {
    int value_size;
    switch (data->type) {
        case 0: value_size = 1; break;
        case 21: value_size = sizeVarInt(data->value.pose); break;
        default: return -1;
    }
    return 1 + sizeVarInt(data->type) + value_size;
}

int sizeEntityMetadata(EntityData* metadata, size_t length) {
    int total_size = 0;
    for (size_t i = 0; i < length; i++) {
        int size = sizeEntityData(&metadata[i]);
        if (size == -1) return -1;
        total_size += size;
    }
    return total_size;
}

// Additional helper functions that were referenced
uint8_t getItemDefensePoints(uint16_t item) {
    switch (item) {
        case I_leather_helmet: return 1;
        case I_golden_helmet: return 2;
        case I_iron_helmet: return 2;
        case I_diamond_helmet: case I_netherite_helmet: return 3;
        case I_leather_chestplate: return 3;
        case I_golden_chestplate: return 5;
        case I_iron_chestplate: return 6;
        case I_diamond_chestplate: case I_netherite_chestplate: return 8;
        case I_leather_leggings: return 2;
        case I_golden_leggings: return 3;
        case I_iron_leggings: return 5;
        case I_diamond_leggings: case I_netherite_leggings: return 6;
        case I_leather_boots: return 1;
        case I_golden_boots: return 1;
        case I_iron_boots: return 2;
        case I_diamond_boots: case I_netherite_boots: return 3;
        default: return 0;
    }
}

uint8_t getPlayerDefensePoints(PlayerData* player) {
    return getItemDefensePoints(player->inventory_items[39]) +
           getItemDefensePoints(player->inventory_items[38]) +
           getItemDefensePoints(player->inventory_items[37]) +
           getItemDefensePoints(player->inventory_items[36]);
}

uint8_t getArmorItemSlot(uint16_t item) {
    switch (item) {
        case I_leather_helmet: case I_golden_helmet: case I_iron_helmet:
        case I_diamond_helmet: case I_netherite_helmet: return 39;
        case I_leather_chestplate: case I_golden_chestplate: case I_iron_chestplate:
        case I_diamond_chestplate: case I_netherite_chestplate: return 38;
        case I_leather_leggings: case I_golden_leggings: case I_iron_leggings:
        case I_diamond_leggings: case I_netherite_leggings: return 37;
        case I_leather_boots: case I_golden_boots: case I_iron_boots:
        case I_diamond_boots: case I_netherite_boots: return 36;
        default: return 255;
    }
}

uint8_t handlePlayerEating(PlayerData* player, uint8_t just_check) {
    if (player->hunger >= 20) return false;

    uint16_t* held_item = &player->inventory_items[player->hotbar];
    uint8_t* held_count = &player->inventory_count[player->hotbar];

    if (*held_item == 0 || *held_count == 0) return false;

    uint8_t food = 0;
    uint16_t saturation = 0;

    switch (*held_item) {
        case I_chicken: food = 2; saturation = 600; break;
        case I_beef: food = 3; saturation = 900; break;
        case I_porkchop: food = 3; saturation = 300; break;
        case I_mutton: food = 2; saturation = 600; break;
        case I_cooked_chicken: food = 6; saturation = 3600; break;
        case I_cooked_beef: food = 8; saturation = 6400; break;
        case I_cooked_porkchop: food = 8; saturation = 6400; break;
        case I_cooked_mutton: food = 6; saturation = 4800; break;
        case I_rotten_flesh: food = 4; saturation = 0; break;
        case I_apple: food = 4; saturation = 1200; break;
        default: break;
    }

    if (just_check) return food != 0;

    player->saturation += saturation;
    player->hunger += food;
    if (player->hunger > 20) player->hunger = 20;

    *held_count -= 1;
    if (*held_count == 0) *held_item = 0;

    sc_entityEvent(player->client_fd, player->client_fd, 9);
    sc_setHealth(player->client_fd, player->health, player->hunger, player->saturation);
    sc_setContainerSlot(player->client_fd, 0, serverSlotToClientSlot(0, player->hotbar), *held_count, *held_item);

    return true;
}

void handleFluidMovement(short x, uint8_t y, short z, uint8_t fluid, uint8_t block) {
    uint8_t level = block - fluid;

    uint8_t adjacent[4] = {
        getBlockAt(x + 1, y, z),
        getBlockAt(x - 1, y, z),
        getBlockAt(x, y, z + 1),
        getBlockAt(x, y, z - 1)
    };

    if (level != 0) {
        uint8_t connected = false;
        for (int i = 0; i < 4; i++) {
            if (adjacent[i] == block - 1) {
                connected = true;
                break;
            }
        }
        if (!connected) {
            makeBlockChange(x, y, z, B_air);
            checkFluidUpdate(x + 1, y, z, adjacent[0]);
            checkFluidUpdate(x - 1, y, z, adjacent[1]);
            checkFluidUpdate(x, y, z + 1, adjacent[2]);
            checkFluidUpdate(x, y, z - 1, adjacent[3]);
            return;
        }
    }

    uint8_t block_below = getBlockAt(x, y - 1, z);
    if (isReplaceableBlock(block_below)) {
        makeBlockChange(x, y - 1, z, fluid);
        handleFluidMovement(x, y - 1, z, fluid, fluid);
        return;
    }

    if (level == 3 && fluid == B_lava) return;
    if (level == 7) return;

    if (isReplaceableFluid(adjacent[0], level, fluid)) {
        makeBlockChange(x + 1, y, z, block + 1);
        handleFluidMovement(x + 1, y, z, fluid, block + 1);
    }
    if (isReplaceableFluid(adjacent[1], level, fluid)) {
        makeBlockChange(x - 1, y, z, block + 1);
        handleFluidMovement(x - 1, y, z, fluid, block + 1);
    }
    if (isReplaceableFluid(adjacent[2], level, fluid)) {
        makeBlockChange(x, y, z + 1, block + 1);
        handleFluidMovement(x, y, z + 1, fluid, block + 1);
    }
    if (isReplaceableFluid(adjacent[3], level, fluid)) {
        makeBlockChange(x, y, z - 1, block + 1);
        handleFluidMovement(x, y, z - 1, fluid, block + 1);
    }
}

#ifdef ENABLE_PICKUP_ANIMATION
void playPickupAnimation(PlayerData* player, uint16_t item, double x, double y, double z) {
    sc_spawnEntity(player->client_fd, -1, (uint8_t*)player->name, 69, x + 0.5, y + 0.5, z + 0.5, 0, 0);

    writeVarInt(player->client_fd, 12 + sizeVarInt(item));
    writeByte(player->client_fd, 0x5C);
    writeVarInt(player->client_fd, -1);

    writeByte(player->client_fd, 8);
    writeByte(player->client_fd, 7);
    writeByte(player->client_fd, 1);
    writeVarInt(player->client_fd, item);
    writeByte(player->client_fd, 0);
    writeByte(player->client_fd, 0);
    writeByte(player->client_fd, 0xFF);

    sc_pickupItem(player->client_fd, -1, player->client_fd, 1);
    sc_removeEntity(player->client_fd, -1);
}
#endif