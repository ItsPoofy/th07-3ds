#pragma once

#include "ActiveRange.hpp"
#include "ItemManager.hpp"
#include "ZunMath.hpp"
#include "ZunResult.hpp"
#include "utils.hpp"

extern u32 *g_BulletColor;

enum BulletState
{
    BULLET_INACTIVE,
    BULLET_NORMAL,
    BULLET_SPAWNING_FAST,
    BULLET_SPAWNING_NORMAL,
    BULLET_SPAWNING_SLOW,
    BULLET_DESPAWN,
    BULLET_END_ARRAY,
};

enum LaserState
{
    LASER_SPAWNING,
    LASER_ACTIVE,
    LASER_DESPAWNING,
};

enum BulletAimMode
{
    BULLET_AIM_SPREAD_AIMED,
    BULLET_AIM_SPREAD_ABSOLUTE,
    BULLET_AIM_RING_AIMED,
    BULLET_AIM_RING_ABSOLUTE,
    BULLET_AIM_RING_SHIFTED_AIMED,
    BULLET_AIM_RING_SHIFTED_ABSOLUTE,
    BULLET_AIM_ANGLE_RANDOM,
    BULLET_AIM_RING_SPEED_RANDOM,
    BULLET_AIM_RANDOM,
};

struct BulletTypeInfo
{
    i32 anmFileIdx;
    i32 spawnFastIdx;
    i32 spawnNormalIdx;
    i32 spawnSlowIdx;
    i32 spawnDonutIdx;
};

struct BulletTypeSprites
{
    AnmVm spriteBullet;
    AnmVm spriteSpawnEffectFast;
    AnmVm spriteSpawnEffectNormal;
    AnmVm spriteSpawnEffectSlow;
    AnmVm spriteSpawnEffectDonut;
    ZunVec3 grazeSize;
    u8 unused_b88;
    u8 bulletHeight;
    u8 collisionType;
    // pad 1
};

// The template owns all three scripts. A live bullet runs at most one
// spawn script, but can enter the cancel animation from any state.
struct BulletSprites
{
    ZunVec3 grazeSize;
    u8 unused_b88;
    u8 bulletHeight;
    u8 collisionType;
    AnmVm spriteBullet;
    AnmVm spawn;
    AnmVm spriteSpawnEffectDonut;

    void CopyProperties(const BulletTypeSprites &source)
    {
        grazeSize = source.grazeSize;
        unused_b88 = source.unused_b88;
        bulletHeight = source.bulletHeight;
        collisionType = source.collisionType;
    }

    void Replace(const BulletTypeSprites &source, unsigned state)
    {
        CopyProperties(source);
        spriteBullet = source.spriteBullet;
        spriteSpawnEffectDonut = source.spriteSpawnEffectDonut;
        spriteSpawnEffectDonut.UpdateBulletFrame();
        switch (state)
        {
        case BULLET_SPAWNING_FAST:
            spawn = source.spriteSpawnEffectFast;
            break;
        case BULLET_SPAWNING_NORMAL:
            spawn = source.spriteSpawnEffectNormal;
            break;
        case BULLET_SPAWNING_SLOW:
            spawn = source.spriteSpawnEffectSlow;
            break;
        }
    }

    void UpdateEffectPrev()
    {
        spawn.UpdateBulletFrame();
        spriteSpawnEffectDonut.UpdateBulletFrame();
    }
};

struct BulletCommand
{
    f32 speed;
    f32 angle;
    i32 duration;
    i32 loopCount;
    u32 type;
    i32 flag;
};

struct BulletCommandState
{
    ZunTimer timer;
    f32 speed;
    f32 angle;
    ZunVec3 vec3;
    i32 duration;
    i32 maxTimes;
    i32 minTimes;
};

struct EnemyBulletShooter
{
    EnemyBulletShooter()
    {
        memset(this, 0, sizeof(EnemyBulletShooter));
        this->soundOverride = -1;
    }

    BulletCommand *AddCommand(i32 command, i32 flag, u32 type);
    void AddAngleAccelCommand(i32 command, i32 flag, i32 duration, f32 angle, f32 speed);
    void AddDirChangeCommand(i32 command, i32 flag, i32 duration, i32 loopCount, f32 speed,
                             f32 angle);
    void AddSpawnDelayCommand(i32 command, i32 flag, i32 duration);
    void AddTargetVelocityCommand(i32 command, i32 flag, i32 duration, f32 speed, f32 angle);

    i16 sprite;
    i16 spriteOffset;
    ZunVec3 pos;
    f32 angle1;
    f32 angle2;
    f32 speed1;
    f32 speed2;
    BulletCommand commands[6];
    i32 unused_b0[3];
    i16 count1;
    i16 count2;
    u16 aimMode;
    i16 unused_c2;
    u32 flags;
    i32 soundIdx;
    i32 soundOverride;
    BulletTypeSprites *sprites;
};

struct EnemyLaserShooter
{
    EnemyLaserShooter()
    {
        memset(this, 0, sizeof(EnemyLaserShooter));
        this->soundOverride = -1;
    }

    i16 sprite;
    i16 spriteOffset;
    ZunVec3 pos;
    f32 angle1;
    f32 angle2;
    f32 speed1;
    f32 speed2;
    BulletCommand commands[5];
    f32 startOffset;
    f32 endOffset;
    f32 startLength;
    f32 width;
    i32 startTime;
    i32 duration;
    i32 endTime;
    i32 hitboxStartTime;
    i32 hitboxEndTime;
    i32 unused_bc;
    u16 type;
    i16 unused_c2;
    u32 flags;
    i32 unused_c8;
    i32 soundOverride;
    i32 unused_d0;
};

struct Laser
{
    void UpdateRotationZFromAngle()
    {
        f32 angle = utils::AddNormalizeAngle(ZUN_PI / 2.0f + this->angle, 0.0f);
        this->vm0.rotation.z = angle;
    }

    struct AnmVm vm0;
    struct AnmVm vm1;
    ZunVec3 pos;
    ZunVec3 prevPos;
    f32 angle;
    f32 prevAngle;
    f32 startOffset;
    f32 prevStartOffset;
    f32 endOffset;
    f32 prevEndOffset;
    f32 startLength;
    f32 width;
    f32 targetWidth;
    f32 speed;
    i32 startTime;
    i32 hitboxStartTime;
    i32 duration;
    i32 endTime;
    i32 hitboxEndTime;
    ZunBool isInUse;
    ZunTimer timer;
    u16 flags;
    i16 color;
    u8 state;
    u8 hideWarning;
    // pad 2
};

// The simulation scans Bullet records in slot order. Animation and command
// storage has the same lifetime and slot number, but a separate stride.
struct BulletPayload
{
    BulletSprites sprites;
    BulletCommand commands[5];
    BulletCommandState commandStates[5];
};

struct Bullet
{
    BulletCommand *AddCommand(i32 command, i32 flag, u32 type);
    void AddAngleAccelCommand(i32 command, i32 flag, i32 duration, f32 angle, f32 speed);
    void AddTargetVelocityCommand(i32 command, i32 flag, i32 duration, f32 speed, f32 angle);
    void RunCommands();

    void UpdatePrev()
    {
        prevPos = pos;
        prevAngle = angle;
        if (state == BULLET_DESPAWN)
        {
            payload->sprites.spriteSpawnEffectDonut.UpdateBulletFrame();
            return;
        }

        // A spawn can finish and run the normal animation in the same tick.
        payload->sprites.spriteBullet.UpdateBulletFrame();
        if (state != BULLET_NORMAL)
            payload->sprites.spawn.UpdateBulletFrame();
    }

    void UpdateBulletBurstSpeed();
    void UpdateBulletTargetVelocity();
    void UpdateBulletTargetAngle();
    void UpdateBulletDirChangeAndResume();
    void UpdateBulletDirChangeAbsoluteAndResume();
    void UpdateBulletDirChangeAimAtPlayer();
    void UpdateBulletBounce();

    AnmVm *PrepareDraw();

    void Initialize()
    {
        this->state = BULLET_INACTIVE;
        this->timer1 = 0;
        this->timer2 = 0;
    }

    void ClearCommand(i32 idx)
    {
        payload->commands[idx].type = 0;
        commandBlocked = false;
    }

    ZunVec3 pos;
    ZunVec3 prevPos;
    ZunVec3 velocity;
    f32 speed;
    f32 angle;
    f32 prevAngle;
    ZunTimer timer1;
    ZunTimer timer2;
    i32 spawnDelay;
    u16 exFlags;
    u16 moreFlags;
    i16 spriteOffset;
    u16 state;
    u16 outOfBoundsTime;
    u8 grazed : 1;
    u8 commandBlocked : 1;
    u8 curCmdIdx;
    i32 state2;
    i32 soundIdx;
    BulletPayload *payload;
};

#define MAX_BULLETS 1024

struct BulletManager
{
    BulletManager()
    {
        Initialize();
    }

    void Initialize()
    {
        memset(this, 0, sizeof(BulletManager));
        this->bullets[MAX_BULLETS].state = BULLET_END_ARRAY;
        this->itemType = ITEM_POINT_BULLET;
    }

    static ZunResult RegisterChain(const char *etamaAnmPath);
    static void CutChain();

    static ZunResult AddedCallback(BulletManager *arg);
    static ZunResult DeletedCallback(BulletManager *arg);
    static u32 OnUpdate(BulletManager *arg);
    static u32 OnDraw(BulletManager *arg);

    i32 DespawnBullets(i32 maxScore, ZunBool turnIntoItem);
    void RemoveAllBullets(i32 itemState);
    void RemoveBulletsInRadius(ZunVec3 *centerPos, f32 radius);
    static void SetActiveSpriteByResolution(AnmVm *sprite, AnmVm *bulletTypeTemplate,
                                            Bullet *bullet, i32 spriteOffset);
    i32 SpawnBulletPattern(struct EnemyBulletShooter *bulletProps);
    Laser *SpawnLaserPattern(struct EnemyLaserShooter *laserProps);
    i32 SpawnSingleBullet(EnemyBulletShooter *bulletProps, i32 x, i32 y, f32 angle, f32 bulletSpeed);
    void StopBulletMovement();

    template <class Visit> void ForEachScriptBullet(Visit visit)
    {
        // The previous update's count only selects a traversal. Scripts check
        // state themselves, and may spawn into later slots during the scan.
        if (bulletCount >= MAX_BULLETS / 3)
        {
            for (unsigned index = 0; index < MAX_BULLETS; ++index)
                visit(&bullets[index], index);
            return;
        }
        for (unsigned index = occupied.Next(0); index < MAX_BULLETS; index = occupied.Next(index + 1))
            visit(&bullets[index], index);
    }

    BulletTypeSprites bulletTypeTemplates[16];
    Bullet bullets[MAX_BULLETS + 1];
    BulletPayload payloads[MAX_BULLETS + 1];
    Laser lasers[64];
    SlotMask<64> laserSlots;
    i32 bulletCount;
    i32 screenClearTime;
    ZunTimer time;
    i32 updateCount;
    const char *etamaAnmPath;
    Bullet *AllocateBullet();
    void ReleaseBullet(Bullet *bullet);
    static_assert(MAX_BULLETS % 32 == 0);
    SlotMask<MAX_BULLETS> occupied;
    unsigned nextBulletIndex;
    ItemType itemType;
};

extern BulletManager g_BulletManager;
