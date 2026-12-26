#include <touhou_ctr/Log.hpp>
#include "ctr/Menu.hpp"
#include <memory>
#include <sys/stat.h>
#include <string>
#include "ReplayManager.hpp"

#include "Chain.hpp"
#include "Controller.hpp"
#include "EffectManager.hpp"
#include "EnemyManager.hpp"
#include "FileSystem.hpp"
#include "GameManager.hpp"
#include "Gui.hpp"
#include "Player.hpp"
#include "Rng.hpp"
#include "Supervisor.hpp"
#include "dxutil.hpp"
#include "pbg4/Lzss.hpp"
#include <cstdio>
#include <algorithm>
#include <iterator>

ReplayManager *g_ReplayManager;

namespace
{
std::unique_ptr<ReplayFile, decltype(&ReplayManager::FreeReplay)> pendingReplay(nullptr, ReplayManager::FreeReplay);
}

bool ReplayManager::PreparePlayback()
{
    ReplayFile *file = g_ReplayManager ? g_ReplayManager->data : nullptr;
    if (!file)
    {
        auto *raw = (ReplayFile *)FileSystem::OpenFile(g_GameManager.replayFilename, !g_GameManager.demo);
        pendingReplay.reset(ValidateReplayData(raw, g_LastFileSize));
        file = pendingReplay.get();
    }
    // GameManager increments currentStage after loading the player.
    const int index = std::min(int(g_GameManager.currentStage), REPLAY_STAGE_COUNT - 1);
    if (!file || index < 0 || !file->stageReplayData[index])
        return false;

    const auto tag = file->stageReplayData[index]->unused_28;
    Ctr::Settings options = Ctr::settings;
    options.autoCollect = tag == StageReplayData::AlwaysCollect;
    options.gameplayBugFixes = 0;
    if (file->stageReplayData[index]->HasPortSettings())
    {
        const unsigned flags = unsigned(tag) >> 16;
        options.autoCollect = flags & 1;
        options.english = (flags & 2) != 0;
        options.newSprites = (flags & 8) != 0;
        options.gameplayBugFixes = (flags & StageReplayData::GameplayBugFixesFlag) != 0;
    }
    return Ctr::SetReplaySettings(&options);
}

u32 ReplayManager::OnUpdateRng(ReplayManager *arg)
{
    // This recording callback runs before the stage and player. Keep playback
    // on its own input stream and record the resulting events after gameplay.
    if (g_GameManager.notInMenu)
    {
        g_LastFrameGameInput = g_CurFrameGameInput;
        g_CurFrameGameInput = g_CurFrameRawInput;
        // Consume the resume press before both dialogue processing and recording.
        if (!g_Gui.HasCurrentMsgIdx() || !IS_PRESSED_RAW(TH_BUTTON_SHOOT))
            arg->suppressDialogueShot = false;
        else if (g_GameManager.isPaused)
            arg->suppressDialogueShot = true;
        if (arg->suppressDialogueShot)
            g_CurFrameGameInput &= ~TH_BUTTON_SHOOT;
    }
    arg->replayEventFlags = 0;
    arg->rngSeed = g_Rng.seed;
    g_Rng.generationCount = 0;
    if (g_GameManager.isPaused)
    {
        arg->replayEventFlags |= 256;
    }
    g_GameManager.isPaused = FALSE;
    return CHAIN_CALLBACK_RESULT_CONTINUE;
}

u32 ReplayManager::OnUpdateRecord(ReplayManager *arg)
{
    u16 curInput;
    i32 stage;

    if (!g_GameManager.notInMenu)
    {
        return CHAIN_CALLBACK_RESULT_CONTINUE;
    }

    if (g_GameManager.defaultCfg->slowMode)
    {
        return CHAIN_CALLBACK_RESULT_CONTINUE;
    }
    if (g_Supervisor.timingBad)
    {
        return CHAIN_CALLBACK_RESULT_CONTINUE;
    }

    stage = g_GameManager.currentStage - 1;
    if (stage >= REPLAY_STAGE_COUNT) // PHANTASMSTAGE
    {
        stage = 6; // EXTRASTAGE
    }
    if (arg->stopped || arg->recordingOverflow)
        return CHAIN_CALLBACK_RESULT_CONTINUE;
    const auto &inputs = arg->data->stageReplayData[stage]->replayInputs;
    if (arg->replayInputs >= std::end(inputs) - 2)
    {
        arg->recordingOverflow = true;
        return CHAIN_CALLBACK_RESULT_CONTINUE;
    }
    curInput = g_CurFrameGameInput;
    arg->replayInputs++;
    arg->replayInputsByStage[stage] = arg->replayInputs + 1;
    arg->replayInputs->frameNum = curInput;
    arg->replayInputs->inputKey = arg->replayEventFlags;
    if (arg->frameId % 30 == 0)
    {
        arg->fpsCursor[0] = (u8)(g_Supervisor.curFps > 60 ? 60 : g_Supervisor.curFps) |
                            ((g_Supervisor.timingErrorCount != 0) ? 128 : 0);
        arg->fpsCursor[1] = (u8)(g_Supervisor.curFps > 60 ? 60 : g_Supervisor.curFps);
        arg->stageFpsDataPointers[stage] = &arg->fpsCursor[2];
        arg->fpsCursor++;
    }
    arg->frameId++;
    return CHAIN_CALLBACK_RESULT_CONTINUE;
}

u32 ReplayManager::OnUpdatePlaybackLowPrio(ReplayManager *arg)
{
    if (!g_GameManager.notInMenu)
    {
        return CHAIN_CALLBACK_RESULT_CONTINUE;
    }

    if (arg->checkReplayEvents && arg->frameId > 0)
    {
        // Compare gameplay events after the player, enemies and items have updated.
        // Pause and resume are local inputs.
        const unsigned expected = arg->replayInputs[-1].inputKey & 0x7f;
        const unsigned actual = arg->replayEventFlags & 0x7f;
        if (expected != actual)
        {
            TouhouCtr::Log::Error("Replay mismatch: stage %d frame %d, expected events %02x, got %02x",
                                  int(g_GameManager.currentStage), arg->frameId - 1, expected, actual);
            arg->checkReplayEvents = false;
        }
    }

    if (g_Gui.HasCurrentMsgIdx() && g_Gui.IsDialogueSkippable() && arg->frameId % 3 != 2)
    {
        return CHAIN_CALLBACK_RESULT_RESTART_FROM_FIRST_JOB;
    }
    if (g_GameManager.replayStage == 2 && !g_EnemyManager.HasActiveBoss() && arg->frameId % 5 != 4)
    {
        return CHAIN_CALLBACK_RESULT_RESTART_FROM_FIRST_JOB;
    }

    return CHAIN_CALLBACK_RESULT_CONTINUE;
}

u32 ReplayManager::OnUpdatePlayback(ReplayManager *arg)
{
    if (!g_GameManager.notInMenu)
    {
        return CHAIN_CALLBACK_RESULT_CONTINUE;
    }

    if (g_GameManager.defaultCfg->slowMode)
    {
        return CHAIN_CALLBACK_RESULT_CONTINUE;
    }

    const int index = std::min(int(g_GameManager.currentStage) - 1, REPLAY_STAGE_COUNT - 1);
    if (arg->replayInputs >= arg->replayInputsByStage[index])
    {
        g_Supervisor.curState = SUPERVISOR_STATE_REPLAY_END;
        return CHAIN_CALLBACK_RESULT_CONTINUE;
    }
    g_LastFrameGameInput = g_CurFrameGameInput;
    arg->replayEventFlags = 0;
    g_CurFrameGameInput = arg->replayInputs->frameNum;
    arg->replayInputs = arg->replayInputs + 1;
    g_IsEighthFrameOfHeldInput = 0;
    if (g_LastFrameGameInput == g_CurFrameGameInput)
    {
        if (g_NumOfFramesInputsWereHeld >= 30)
        {
            if (g_NumOfFramesInputsWereHeld % 8 == 0)
            {
                g_IsEighthFrameOfHeldInput = 1;
            }
            if (g_NumOfFramesInputsWereHeld >= 38)
            {
                g_NumOfFramesInputsWereHeld = 30;
            }
        }
        g_NumOfFramesInputsWereHeld++;
    }
    else
    {
        g_NumOfFramesInputsWereHeld = 0;
    }
    if (arg->frameId % 30 == 0 && arg->fpsCursor + 1 < arg->stageFpsDataPointers[index])
    {
        g_Supervisor.curFps = (i16) * (arg->fpsCursor + 1) & 0x7f;
        g_Supervisor.isFpsBad = (i32) * (arg->fpsCursor + 1) >> 7;
        arg->fpsCursor++;
    }
    arg->frameId = arg->frameId + 1;
    return CHAIN_CALLBACK_RESULT_CONTINUE;
}

ZunResult ReplayManager::AddedCallbackRecord(ReplayManager *arg)
{
    StageReplayData *prevData;
    i8 *fpsData;
    i32 i;
    StageReplayData *replayData;

    arg->stopped = false;
    arg->suppressDialogueShot = false;
    arg->frameId = 0;
    arg->unused_40 = NULL;
    if (!arg->data)
    {
        arg->data = new ReplayFile;
        memset(arg->data, 0, sizeof(ReplayFile));
        memcpy(&arg->data->head.magic, "T7RP", 4);
        arg->data->data.shotType = g_GameManager.shotTypeAndCharacter;
        arg->data->head.version = REPLAY_VERSION;
        arg->data->data.majorVersion = REPLAY_VERSION_MAJOR;
        arg->data->data.minorVersion = REPLAY_VERSION_MINOR;
        memcpy(arg->data->data.replayStr, "0100", 4);
        arg->data->data.versionChar2 = 'b';
        arg->data->data.exeSize = g_Supervisor.exeSize;
        arg->data->data.exeChecksum = g_Supervisor.exeChecksum;
        arg->data->data.difficulty = g_GameManager.difficulty;
        memcpy(arg->data->data.name, "NO NAME", 4);
        arg->data->data.cfg = *g_GameManager.defaultCfg;
        for (i = 0; i < REPLAY_STAGE_COUNT; i++)
        {
            arg->data->stageReplayData[i] = NULL;
            arg->data->stageFpsData[i] = NULL;
        }
    }
    else if (g_GameManager.currentStage - 2 >= 0)
    {
        prevData = arg->data->stageReplayData[g_GameManager.currentStage - 2];
        if (prevData)
        {
            prevData->score = g_GameManager.globals->score;
        }
    }
    i = g_GameManager.currentStage - 1;
    if (i >= REPLAY_STAGE_COUNT) // PHANTASMSTAGE
    {
        i = 6; // EXTRASTAGE
    }
    SAFE_FREE(arg->data->stageReplayData[i]);
    SAFE_FREE(arg->data->stageFpsData[i]);
    arg->data->stageReplayData[i] = (StageReplayData *)malloc(sizeof(StageReplayData));
    // Two overlapping samples every 30 frames.
    arg->data->stageFpsData[i] = (i8 *)calloc(sizeof(StageReplayData) / (30 * sizeof(ReplayDataInput)) + 2, 1);
    if (!arg->data->stageReplayData[i] || !arg->data->stageFpsData[i])
    {
        arg->recordingOverflow = true;
        return ZUN_SUCCESS;
    }

    replayData = arg->data->stageReplayData[i];
    fpsData = arg->data->stageFpsData[i];

    // TH06's R, version, flags layout. Bit 2 is reserved for its retexture option.
    const auto &options = Ctr::settings;
    const int flags = (options.autoCollect ? 1 : 0) | (options.english ? 2 : 0) |
                      (options.newSprites ? 8 : 0) |
                      (g_GameManager.gameplayBugFixes ? StageReplayData::GameplayBugFixesFlag : 0);
    replayData->unused_28 = 'R' | (1 << 8) | (flags << 16);
    replayData->grazeInTotal = g_GameManager.globals->grazeInTotal;
    replayData->bombsRemaining = g_GameManager.globals->bombsRemaining;
    replayData->livesRemaining = g_GameManager.globals->livesRemaining;
    replayData->currentPower = g_GameManager.globals->currentPower;
    replayData->rank = g_GameManager.rank.rank;
    replayData->pointItemsCollectedForExtend = g_GameManager.globals->pointItemsCollectedForExtend;
    replayData->stageRngSeed = g_GameManager.stageRngSeed;
    replayData->powerItemCountForScore = g_GameManager.powerItemCountForScore;
    replayData->cherry = g_GameManager.cherry - g_GameManager.globals->cherryStart;
    replayData->cherryMax = g_GameManager.cherryMax - g_GameManager.globals->cherryStart;
    replayData->cherryPlus = g_GameManager.cherryPlus - g_GameManager.globals->cherryStart;
    replayData->spellCardsCaptured = (u8)g_GameManager.globals->spellCardsCaptured;
    replayData->extendsFromPointItems = g_GameManager.globals->extendsFromPointItems;
    replayData->nextNeededPointItemsForExtend =
        g_GameManager.globals->nextNeededPointItemsForExtend;

    arg->replayInputs = replayData->replayInputs;

    arg->fpsCursor = fpsData;
    *arg->replayInputs = {};
    arg->stageFpsDataPointers[i] = fpsData + 2;
    arg->unused_82 = 0;
    return ZUN_SUCCESS;
}

void ReplayManager::FreeReplay(ReplayFile *replay)
{
    if (replay)
    {
        free(replay->rawData);
        delete replay;
    }
}

ReplayFile *ReplayManager::ValidateReplayData(ReplayFile *data, i32 size)
{
    ReplayFile *parsed;
    u8 *dataDecompressed;
    u8 *csumPtr;
    u32 csum;
    u8 *curByte;
    u8 obfOffset;
    i32 i;
    u32 end;
    bool present;

    u8 *rawFile = (u8 *)data;
    ReplayHeader *rawHead = (ReplayHeader *)rawFile;

    if (!rawFile)
    {
        return NULL;
    }

    u32 magicT7RP;
    memcpy(&magicT7RP, "T7RP", 4);

    if (size < (i32)sizeof(ReplayHeader) || rawHead->magic != magicT7RP)
    {
        goto bad;
    }

    if (rawHead->version != REPLAY_VERSION)
    {
        goto bad;
    }

    curByte = rawFile + offsetof(ReplayHeader, replaySize);
    obfOffset = rawHead->key;
    for (i32 i = 0; i < size - offsetof(ReplayHeader, replaySize); i++, curByte++)
    {
        *curByte -= obfOffset;
        obfOffset += 7;
    }

    csumPtr = &rawHead->key;
    csum = 0x3f000318;
    for (i32 i = 0; i < size - (i32)offsetof(ReplayHeader, key); i++, csumPtr++)
    {
        csum += *csumPtr;
    }
    if (csum != u32(rawHead->checksum))
    {
        goto bad;
    }

    if (rawHead->compressedSize != size - (i32)sizeof(ReplayHeader) ||
        rawHead->sizeWithoutHeader < (i32)sizeof(ReplayData) ||
        rawHead->sizeWithoutHeader > (i32)(sizeof(ReplayData) + REPLAY_STAGE_COUNT * 2 * sizeof(StageReplayData)) ||
        rawHead->replaySize != rawHead->sizeWithoutHeader + (i32)sizeof(ReplayHeader))
        goto bad;

    dataDecompressed = (u8 *)malloc(rawHead->replaySize);
    if (!dataDecompressed || !Lzss::Decompress(rawFile + sizeof(ReplayHeader), rawHead->compressedSize,
                                              dataDecompressed + sizeof(ReplayHeader), rawHead->sizeWithoutHeader))
    {
        free(dataDecompressed);
        goto bad;
    }
    memcpy(dataDecompressed, rawHead, sizeof(ReplayHeader));
    parsed = new ReplayFile;
    parsed->head = *(ReplayHeader *)dataDecompressed;
    parsed->data = *(ReplayData *)(dataDecompressed + sizeof(ReplayHeader));
    parsed->rawData = dataDecompressed;

    // Inputs are contiguous, followed by one FPS stream per recorded stage.
    end = rawHead->replaySize;
    present = false;
    for (i = REPLAY_STAGE_COUNT - 1; i >= 0; --i)
    {
        const u32 fps = rawHead->stageFpsDataOffsets[i];
        if (fps && fps < end)
        {
            end = fps;
            present = true;
        }
        else if (fps || rawHead->stageReplayDataOffsets[i])
            goto invalid;
        parsed->stageFpsData[i] = fps ? (i8 *)(dataDecompressed + fps) : nullptr;
    }
    for (i = REPLAY_STAGE_COUNT - 1; i >= 0; --i)
    {
        const u32 offset = rawHead->stageReplayDataOffsets[i];
        if (offset)
        {
            if (!parsed->stageFpsData[i] || offset < sizeof(ReplayHeader) + sizeof(ReplayData) ||
                offset >= end || offset % 4 || end % 4 || end - offset > sizeof(StageReplayData) ||
                end - offset < offsetof(StageReplayData, replayInputs) + sizeof(ReplayDataInput))
                goto invalid;
            end = offset;
        }
        else if (parsed->stageFpsData[i])
            goto invalid;
        parsed->stageReplayData[i] = offset ? (StageReplayData *)(dataDecompressed + offset) : nullptr;
    }

    if (!present || parsed->data.shotType >= 6 || parsed->data.difficulty >= 6 || parsed->data.cfg.slowMode)
        goto invalid;

    free(rawFile);
    return parsed;

invalid:
    FreeReplay(parsed);
bad:
    free(rawFile);
    return NULL;
}

ZunResult ReplayManager::AddedCallbackPlayback(ReplayManager *arg)
{
    i8 *fpsData;
    i32 i;
    StageReplayData *replayData;

    arg->frameId = 0;
    if (!arg->data)
    {
        arg->data = pendingReplay.release();
        if (!arg->data)
        {
            return ZUN_ERROR;
        }
        arg->unused_40 = NULL;
        const auto &header = arg->data->head;
        u32 end = header.replaySize;
        for (i = REPLAY_STAGE_COUNT - 1; i >= 0; --i)
        {
            if (!header.stageFpsDataOffsets[i])
                continue;
            arg->stageFpsDataPointers[i] = (i8 *)(arg->data->rawData + end);
            arg->stageFpsDataSize[i] = end - header.stageFpsDataOffsets[i];
            end = header.stageFpsDataOffsets[i];
        }
        for (i = REPLAY_STAGE_COUNT - 1; i >= 0; --i)
        {
            if (!header.stageReplayDataOffsets[i])
                continue;
            arg->replayInputsByStage[i] = (ReplayDataInput *)(arg->data->rawData + end);
            arg->stageReplayDataSize[i] = end - header.stageReplayDataOffsets[i];
            end = header.stageReplayDataOffsets[i];
        }
    }
    i = g_GameManager.currentStage - 1;
    if (i >= REPLAY_STAGE_COUNT) // PHANTASMSTAGE
    {
        i = 6; // EXTRASTAGE
    }
    if (!arg->data->stageReplayData[i])
    {
        return ZUN_ERROR;
    }

    replayData = arg->data->stageReplayData[i];
    fpsData = arg->data->stageFpsData[i];

    g_GameManager.character = arg->data->data.shotType / 2;
    g_GameManager.shotType = arg->data->data.shotType % 2;
    g_GameManager.shotTypeAndCharacter = arg->data->data.shotType;
    g_GameManager.difficulty = arg->data->data.difficulty;
    g_GameManager.globals->pointItemsCollectedForExtend = replayData->pointItemsCollectedForExtend;
    g_GameManager.rank.rank = replayData->rank;
    g_GameManager.SetLivesRemaining(replayData->livesRemaining);
    g_GameManager.RegenerateGameIntegrityCsum();
    g_GameManager.SetBombsRemainingAndComputeCsum(replayData->bombsRemaining);
    g_GameManager.SetCurrentPower(replayData->currentPower);
    g_GameManager.RegenerateGameIntegrityCsum();
    g_GameManager.globals->grazeInTotal = replayData->grazeInTotal;
    arg->replayInputs = replayData->replayInputs;
    // OnUpdateRecord advances past a reserved zero entry before writing frame zero.
    // Original PC replays and demos use their existing input layout.
    arg->checkReplayEvents = replayData->HasPortSettings();
    if (arg->checkReplayEvents && !arg->replayInputs->frameNum && !arg->replayInputs->inputKey)
        ++arg->replayInputs;
    g_GameManager.powerItemCountForScore = replayData->powerItemCountForScore;
    g_GameManager.cherry = replayData->cherry + g_GameManager.globals->cherryStart;
    g_GameManager.cherryMax = replayData->cherryMax + g_GameManager.globals->cherryStart;
    g_GameManager.cherryPlus = replayData->cherryPlus + g_GameManager.globals->cherryStart;
    if (g_GameManager.cherryPlus >= g_GameManager.globals->cherryStart + 50000)
    {
        g_GameManager.cherryPlus = g_GameManager.globals->cherryStart + 50000;
        g_Player.ActivateBorder();
    }
    *g_GameManager.defaultCfg = arg->data->data.cfg;
    g_Rng.SetSeed(replayData->stageRngSeed);
    g_GameManager.globals->spellCardsCaptured = replayData->spellCardsCaptured;
    g_GameManager.globals->extendsFromPointItems = replayData->extendsFromPointItems;
    g_GameManager.globals->nextNeededPointItemsForExtend =
        replayData->nextNeededPointItemsForExtend;
    arg->fpsCursor = fpsData;
    if (g_GameManager.currentStage >= STAGE2 && g_GameManager.currentStage <= STAGE6 &&
        arg->data->stageReplayData[g_GameManager.currentStage - 2])
    {
        g_GameManager.globals->guiScore = g_GameManager.globals->score =
            arg->data->stageReplayData[g_GameManager.currentStage - 2]->score;
    }
    return ZUN_SUCCESS;
}

ZunResult ReplayManager::DeletedCallback(ReplayManager *arg)
{
    if (arg->action == REPLAY_MANAGER_ACTION_PLAY && !Ctr::SetReplaySettings(nullptr))
        g_Supervisor.curState = SUPERVISOR_STATE_EXIT_ERROR;
    g_Chain.Cut(arg->drawChain);
    arg->drawChain = NULL;
    if (arg->calcChain2)
    {
        g_Chain.Cut(arg->calcChain2);
        arg->calcChain2 = NULL;
    }
    if (arg->rngCalcChain)
    {
        g_Chain.Cut(arg->rngCalcChain);
        arg->rngCalcChain = NULL;
    }
    if (g_ReplayManager->data && g_ReplayManager->action == REPLAY_MANAGER_ACTION_RECORD)
    {
        for (i32 i = 0; i < 7; i++)
        {
            if (g_ReplayManager->data->stageReplayData[i])
            {
                free(g_ReplayManager->data->stageReplayData[i]);
            }
            if (g_ReplayManager->data->stageFpsData[i])
            {
                free(g_ReplayManager->data->stageFpsData[i]);
            }
        }
    }
    FreeReplay(g_ReplayManager->data);

    if (arg->unused_40)
    {
        free(arg->unused_40);
    }

    delete g_ReplayManager;
    g_ReplayManager = NULL;

    return ZUN_SUCCESS;
}

ZunResult ReplayManager::RegisterChain(i32 action, const char *replayFilename)
{
    g_LastFrameGameInput = 0;
    g_CurFrameGameInput = 0;
    if (!g_ReplayManager)
    {
        ReplayManager *mgr = new ReplayManager();
        g_ReplayManager = mgr;
        mgr->data = NULL;
        mgr->action = action;
        mgr->replayFilename = replayFilename;
        switch (action)
        {
        case REPLAY_MANAGER_ACTION_RECORD:
            mgr->calcChain = g_Chain.CreateElem((ChainCallback)OnUpdateRecord);
            mgr->calcChain->addedCallback = (ChainLifecycleCallback)AddedCallbackRecord;
            mgr->calcChain->deletedCallback = (ChainLifecycleCallback)DeletedCallback;
            mgr->drawChain =
                g_Chain.CreateElem((ChainCallback)EffectManager::UpdateNoOp); // idk either bro
            mgr->calcChain->arg = mgr;
            if (g_Chain.AddToCalcChain(mgr->calcChain,
                                       CHAIN_PRIO_CALC_REPLAYMANAGER_RECORD_HIGH_PRIO))
            {
                return ZUN_ERROR;
            }

            mgr->calcChain2 = NULL;
            mgr->rngCalcChain = g_Chain.CreateElem((ChainCallback)OnUpdateRng);
            mgr->rngCalcChain->arg = mgr;
            g_Chain.AddToCalcChain(mgr->rngCalcChain,
                                   CHAIN_PRIO_CALC_REPLAYMANAGER_PLAYBACK_LOW_PRIO);
            break;
        case REPLAY_MANAGER_ACTION_PLAY:
            mgr->calcChain = g_Chain.CreateElem((ChainCallback)OnUpdatePlayback);
            mgr->calcChain->addedCallback = (ChainLifecycleCallback)AddedCallbackPlayback;
            mgr->calcChain->deletedCallback = (ChainLifecycleCallback)DeletedCallback;
            mgr->drawChain = g_Chain.CreateElem((ChainCallback)EffectManager::UpdateNoOp);
            mgr->calcChain->arg = mgr;
            if (g_Chain.AddToCalcChain(mgr->calcChain,
                                       CHAIN_PRIO_CALC_REPLAYMANAGER_PLAYBACK_HIGH_PRIO))
            {
                return ZUN_ERROR;
            }

            mgr->calcChain2 = g_Chain.CreateElem((ChainCallback)OnUpdatePlaybackLowPrio);
            mgr->calcChain2->arg = mgr;
            g_Chain.AddToCalcChain(mgr->calcChain2, CHAIN_PRIO_CALC_REPLAYMANAGER_LOW_PRIO);
            mgr->rngCalcChain = NULL;
            break;
        }
        mgr->drawChain->arg = mgr;
        g_Chain.AddToDrawChain(mgr->drawChain, CHAIN_PRIO_DRAW_REPLAYMANAGER);
    }
    else
    {
        switch (action)
        {
        case REPLAY_MANAGER_ACTION_RECORD:
            AddedCallbackRecord(g_ReplayManager);
            break;
        case REPLAY_MANAGER_ACTION_PLAY:
            return AddedCallbackPlayback(g_ReplayManager);
        }
    }
    return ZUN_SUCCESS;
}

void ReplayManager::StopRecording()
{
    ReplayManager *mgr = g_ReplayManager;

    if (mgr && mgr->action == REPLAY_MANAGER_ACTION_RECORD && !mgr->stopped && !mgr->recordingOverflow)
    {
        mgr->stopped = true;
        mgr->replayInputs++;
        *mgr->replayInputs = {};
        i32 stage = g_GameManager.currentStage - 1;
        if (stage >= REPLAY_STAGE_COUNT) // PHANTASMSTAGE
        {
            stage = 6; // EXTRASTAGE
        }
        mgr->replayInputsByStage[stage] = mgr->replayInputs + 1;
    }
}

static bool WriteReplay(const char *filename, const ReplayHeader &header, const u8 *bytes, int size)
{
    mkdir("replay", 0777);
    const std::string temporary = std::string(filename) + ".tmp";
    FILE *file = std::fopen(temporary.c_str(), "wb");
    if (!file)
        return false;
    bool ok = std::fwrite(&header, sizeof(header), 1, file) == 1 &&
              std::fwrite(bytes, 1, size, file) == size && std::fflush(file) == 0;
    if (std::fclose(file) != 0)
        ok = false;
    if (ok && std::rename(temporary.c_str(), filename) == 0)
        return true;
    std::remove(temporary.c_str());
    return false;
}

bool ReplayManager::SaveReplay(const char *filename, char *replayName)
{
    auto *mgr = g_ReplayManager;
    if (!mgr)
        return false;
    if (!filename)
    {
        g_Chain.Cut(mgr->calcChain);
        return true;
    }
    if (mgr->action != REPLAY_MANAGER_ACTION_RECORD || mgr->recordingOverflow ||
        mgr->data->data.cfg.slowMode || !replayName)
        return false;
    if (!g_GameManager.practice && g_GameManager.difficulty < 4 &&
        memcmp(&g_Supervisor.cfg, &mgr->data->data.cfg, sizeof(g_Supervisor.cfg)) != 0)
        return false;

    StopRecording();
    auto header = mgr->data->head;
    auto data = mgr->data->data;
    header.replaySize = sizeof(header) + sizeof(data);
    for (int i = 0; i < REPLAY_STAGE_COUNT; ++i)
    {
        if (const auto *stage = mgr->data->stageReplayData[i])
        {
            header.stageReplayDataOffsets[i] = header.replaySize;
            mgr->stageReplayDataSize[i] = offsetof(StageReplayData, replayInputs) +
                (mgr->replayInputsByStage[i] - stage->replayInputs) * sizeof(ReplayDataInput);
            header.replaySize += mgr->stageReplayDataSize[i];
        }
    }
    for (int i = 0; i < REPLAY_STAGE_COUNT; ++i)
    {
        if (const auto *fps = mgr->data->stageFpsData[i])
        {
            header.stageFpsDataOffsets[i] = header.replaySize;
            mgr->stageFpsDataSize[i] = mgr->stageFpsDataPointers[i] - fps;
            header.replaySize += mgr->stageFpsDataSize[i];
        }
    }
    header.sizeWithoutHeader = header.replaySize - sizeof(header);
    auto *payload = (u8 *)malloc(header.sizeWithoutHeader);
    if (!payload)
        return false;
    const int last = std::min(int(g_GameManager.currentStage) - 1, REPLAY_STAGE_COUNT - 1);
    for (int i = 0; i < REPLAY_STAGE_COUNT; ++i)
    {
        if (!mgr->data->stageReplayData[i])
            continue;
        auto *stage = payload + (header.stageReplayDataOffsets[i] - sizeof(header));
        memcpy(stage, mgr->data->stageReplayData[i], mgr->stageReplayDataSize[i]);
        if (i == last)
            memcpy(stage, &g_GameManager.globals->score, sizeof(StageReplayData::score));
        memcpy(payload + (header.stageFpsDataOffsets[i] - sizeof(header)),
               mgr->data->stageFpsData[i], mgr->stageFpsDataSize[i]);
    }

    data.score = g_GameManager.globals->guiScore;
    const float speed = g_Supervisor.fpsAccumulator > 0 ?
        (g_Supervisor.framerateMultiplier / g_Supervisor.fpsAccumulator - 0.5f) * 2.f : 1.f;
    data.slowdownRate = (1.f - std::clamp(speed, 0.f, 1.f)) * 100.f;
    data.slowdownRate2 = data.slowdownRate + 1.12f;
    data.slowdownRate3 = data.slowdownRate + 2.34f;
    data.magic30 = 30;
    SDL_strlcpy(data.name, replayName, sizeof(data.name));
    ResultScreen::GetDate(data.date);
    Rng rng = g_Rng;
    header.key = rng.GetRandomU16InRange(128) + 64;
    data.rngValue3 = rng.GetRandomU16InRange(256);
    header.rngValue1 = rng.GetRandomU16InRange(256);
    memcpy(payload, &data, sizeof(data));
    auto *compressed = Lzss::Compress(payload, header.sizeWithoutHeader, &header.compressedSize);
    free(payload);
    if (!compressed)
        return false;

    // The on-disk header includes encrypted sizes. Keep the byte count for writing.
    const int size = header.compressedSize;
    auto *bytes = reinterpret_cast<u8 *>(&header);
    header.checksum = 0x3f000318;
    for (size_t i = offsetof(ReplayHeader, key); i < sizeof(header); ++i)
        header.checksum += bytes[i];
    for (int i = 0; i < size; ++i)
        header.checksum += compressed[i];
    u8 key = header.key;
    for (size_t i = offsetof(ReplayHeader, replaySize); i < sizeof(header); ++i, key += 7)
        bytes[i] += key;
    for (int i = 0; i < size; ++i, key += 7)
        compressed[i] += key;

    const bool saved = WriteReplay(filename, header, compressed, size);
    free(compressed);
    if (saved)
        g_Chain.Cut(mgr->calcChain);
    return saved;
}

void ReplayManager::SaveReplay2(const char *filename)
{
    u8 *curByte;
    u8 obfOffset;
    u8 *csumPtr;
    u32 csum;
    i32 replaySize;
    SDL_IOStream *file;
    ReplayFile replayCopy;
    u8 *replayData;
    i32 stageSize;
    i32 compressedSize;
    u8 *lpBuffer;
    ReplayManager *mgr;
    i32 i;

    if (g_ReplayManager)
    {
        mgr = g_ReplayManager;
        if (!g_GameManager.practice && g_GameManager.difficulty < 4 &&
            memcmp(&g_Supervisor.cfg, &mgr->data->data.cfg, sizeof(g_Supervisor.cfg)) != 0)
        {
            goto SKIP_WRITE;
        }
        if (mgr->data->data.cfg.slowMode)
        {
            goto SKIP_WRITE;
        }
        if (filename)
        {
            Supervisor::DebugPrint("info : Replay File rewrite %s\n", filename);
            replayData = (u8 *)malloc(0x100000);
            replayCopy = *mgr->data;
            i = g_GameManager.currentStage - 1;
            if (i >= REPLAY_STAGE_COUNT) // PHANTASMSTAGE
            {
                i = 6; // EXTRASTAGE
            }
            mgr->data->stageReplayData[i]->score = g_GameManager.globals->score;
            replaySize = sizeof(ReplayHeader);
            replaySize += sizeof(ReplayData);
            for (i = 0; i < REPLAY_STAGE_COUNT; i++)
            {
                if (mgr->data->stageReplayData[i])
                {
                    stageSize = mgr->stageReplayDataSize[i];
                    memcpy((StageReplayData *)(replayData + replaySize - sizeof(ReplayHeader)),
                           mgr->data->stageReplayData[i], stageSize);
                    replayCopy.head.stageReplayDataOffsets[i] = replaySize;
                    replaySize += stageSize;
                }
            }
            for (i = 0; i < REPLAY_STAGE_COUNT; i++)
            {
                if (mgr->data->stageFpsData[i])
                {
                    stageSize = mgr->stageFpsDataSize[i];
                    memcpy((StageReplayData *)(replayData + replaySize - sizeof(ReplayHeader)),
                           mgr->data->stageFpsData[i], stageSize);
                    replayCopy.head.stageFpsDataOffsets[i] = replaySize;
                    replaySize += stageSize;
                }
            }
            replayCopy.data.score = g_GameManager.globals->guiScore;
            replayCopy.head.replaySize = replaySize;
            replayCopy.head.key = g_Rng.GetRandomU16InRange(128) + 64;
            replayCopy.data.rngValue3 = g_Rng.GetRandomU16InRange(256);
            replayCopy.head.rngValue1 = g_Rng.GetRandomU16InRange(256);
            replayCopy.data.slowdownRate2 = replayCopy.data.slowdownRate + 1.12f;
            replayCopy.data.slowdownRate3 = replayCopy.data.slowdownRate + 2.34f;
            replayCopy.data.magic30 = 30;
            memcpy(replayData, &replayCopy.data.rngValue3, sizeof(ReplayData));
            Supervisor::DebugPrint("info : original size %d\n", replaySize);
            replayCopy.head.sizeWithoutHeader = replaySize - sizeof(ReplayHeader);
            lpBuffer = Lzss::Compress(replayData, replayCopy.head.sizeWithoutHeader,
                                      &replayCopy.head.compressedSize);
            free(replayData);
            compressedSize = replayCopy.head.compressedSize;
            csumPtr = &replayCopy.head.key;
            csum = 0x3f000318;
            for (i = 0; i < sizeof(ReplayHeader) - offsetof(ReplayHeader, key); i++, csumPtr++)
            {
                csum += *csumPtr;
            }
            csumPtr = lpBuffer;
            for (i = 0; i < compressedSize; i++, csumPtr++)
            {
                csum += *csumPtr;
            }
            replayCopy.head.checksum = csum;
            curByte = (u8 *)&replayCopy.head.replaySize;
            obfOffset = replayCopy.head.key;
            for (i = 0; i < sizeof(ReplayHeader) - offsetof(ReplayHeader, replaySize);
                 i++, curByte++)
            {
                *curByte += obfOffset;
                obfOffset += 7;
            }
            curByte = lpBuffer;
            for (i = 0; i < compressedSize; i++, curByte++)
            {
                *curByte += obfOffset;
                obfOffset += 7;
            }
            file = SDL_IOFromFile(filename, "wb");
            if (file)
            {
                SDL_WriteIO(file, &replayCopy, sizeof(ReplayHeader));
                SDL_WriteIO(file, lpBuffer, compressedSize);
                SDL_CloseIO(file);
                Supervisor::DebugPrint("info : Size %d -> %d\n", replaySize,
                                       compressedSize + sizeof(ReplayHeader));
                free(lpBuffer);
            }
        }
    SKIP_WRITE:
        g_Chain.Cut(g_ReplayManager->calcChain);
    }
}
