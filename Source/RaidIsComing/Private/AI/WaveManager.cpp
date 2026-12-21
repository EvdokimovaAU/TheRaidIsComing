
#include "AI/WaveManager.h"

#include "AI/GameBalanceManager.h"
#include "AI/EnemySpawner.h"
#include "Construction/RICMoneyComponent.h"
#include "RaidIsComingPlayerController.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "NavigationSystem.h"
#include "TimerManager.h"

// CONSTRUCTOR

AWaveManager::AWaveManager()
{
    PrimaryActorTick.bCanEverTick = false;
}

// BEGIN PLAY

void AWaveManager::BeginPlay()
{
    Super::BeginPlay();

    if (auto* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
    {
        // Recast actors serialized in the levels can retain the previous job limit.
        Navigation->ResetMaxSimultaneousTileGenerationJobsCount();
    }

    UE_LOG(LogTemp, Warning,
        TEXT("[WaveManager] Initialized. Total waves: %d"),
        GetTotalWaves());
}

// END PLAY

void AWaveManager::EndPlay(
    const EEndPlayReason::Type EndPlayReason)
{
    GetWorldTimerManager().ClearTimer(
        NextWaveTimerHandle);

    Super::EndPlay(EndPlayReason);
}

// MANUAL START

void AWaveManager::StartNextWave()
{
    if (bDispatchingWaveEvents ||
        LevelPhase != ERICLevelPhase::Preparation)
    {
        return;
    }

    StartNextWaveInternal();
}

// START NEXT WAVE

void AWaveManager::StartNextWaveInternal()
{
    if (bDispatchingWaveEvents ||
        LevelPhase == ERICLevelPhase::Completed || WaveState == EWaveState::Failed)
    {
        return;
    }

    TGuardValue<bool> EventGuard(
        bDispatchingWaveEvents, true);

    if (WaveState == EWaveState::Spawning ||
        WaveState == EWaveState::InProgress)
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[WaveManager] Current wave is still active"));
        return;
    }

    const int32 NextIndex = CurrentWaveIndex + 1;

    if (NextIndex >= GetTotalWaves())
    {
        if (NextIndex == 0)
            FailLevel(NSLOCTEXT("Waves", "NoWaves", "На уровне не настроены волны. Выйдите в главное меню."));
        UE_LOG(LogTemp, Warning,
            TEXT("[WaveManager] No more waves"));
        return;
    }

    GetWorldTimerManager().ClearTimer(
        NextWaveTimerHandle);

    const FWaveData& NextWave = Waves[NextIndex];

    int32 TotalSwordsmen = 0;
    int32 TotalMages = 0;
    int32 TotalTorchbearers = 0;

    for (const FWaveSpawnGroup& Group :
        NextWave.SpawnGroups)
    {
        TotalSwordsmen += FMath::Max(
            0, Group.SwordsmanCount);

        TotalMages += FMath::Max(
            0, Group.MageCount);

        TotalTorchbearers += FMath::Max(
            0, Group.TorchbearerCount);
    }

    CurrentWaveIndex = NextIndex;

    AliveEnemies = 0;
    bSpawningFinished = false;

    LevelPhase = ERICLevelPhase::Wave;
    WaveState = EWaveState::Spawning;

    if (!ConnectedSpawner.IsValid())
    {
        UE_LOG(LogTemp, Error, TEXT("[WaveManager] Cannot start wave %d: no connected enemy spawner"),
            GetCurrentWaveNumber());
        FailSpawning();
        return;
    }

    UE_LOG(LogTemp, Warning,
        TEXT("[WaveManager] Wave %d started. "
            "Swordsmen: %d | Mages: %d | "
            "Torchbearers: %d | Groups: %d"),
        GetCurrentWaveNumber(),
        TotalSwordsmen,
        TotalMages,
        TotalTorchbearers,
        NextWave.SpawnGroups.Num());

    OnWaveStarted.Broadcast(
        GetCurrentWaveNumber());
}

// REGISTER ENEMY

void AWaveManager::RegisterEnemy()
{
    if (WaveState != EWaveState::Spawning)
    {
        return;
    }

    ++AliveEnemies;

    UE_LOG(LogTemp, Log,
        TEXT("[WaveManager] Enemy registered. Alive: %d"),
        AliveEnemies);
}

// ENEMY DIED

void AWaveManager::NotifyEnemyDied()
{
    if (WaveState != EWaveState::Spawning &&
        WaveState != EWaveState::InProgress)
    {
        return;
    }

    AliveEnemies = FMath::Max(
        0, AliveEnemies - 1);

    UE_LOG(LogTemp, Verbose,
        TEXT("[WaveManager] Enemy died. Remaining: %d"),
        AliveEnemies);

    CheckWaveCompletion();
}

// FINISH SPAWNING

void AWaveManager::FinishSpawning()
{
    if (WaveState != EWaveState::Spawning)
    {
        return;
    }

    bSpawningFinished = true;
    WaveState = EWaveState::InProgress;

    UE_LOG(LogTemp, Warning,
        TEXT("[WaveManager] Spawning finished. "
            "Alive enemies: %d"),
        AliveEnemies);

    CheckWaveCompletion();
}

bool AWaveManager::ConnectSpawner(AEnemySpawner* Spawner)
{
    if (ConnectedSpawner.IsValid() && ConnectedSpawner.Get() != Spawner)
    {
        UE_LOG(LogTemp, Error, TEXT("[WaveManager] Multiple enemy spawners connected to %s"), *GetName());
        return false;
    }
    ConnectedSpawner = Spawner;
    return true;
}

void AWaveManager::DisconnectSpawner(AEnemySpawner* Spawner, bool bLevelIsRunning)
{
    if (!ConnectedSpawner.HasSameIndexAndSerialNumber(TWeakObjectPtr<AEnemySpawner>(Spawner)))
    {
        return;
    }
    ConnectedSpawner.Reset();
    if (bLevelIsRunning && (WaveState == EWaveState::Spawning || WaveState == EWaveState::InProgress))
    {
        UE_LOG(LogTemp, Error, TEXT("[WaveManager] Enemy spawner removed during wave %d"), GetCurrentWaveNumber());
        FailSpawning();
    }
}

void AWaveManager::FailSpawning()
{
    if (WaveState != EWaveState::Spawning && WaveState != EWaveState::InProgress)
    {
        return;
    }

    FailLevel(NSLOCTEXT("Waves", "SpawnFailed", "Не удалось продолжить волну. Перезапустите уровень."));
}

void AWaveManager::FailLevel(const FText& Reason)
{
    WaveState = EWaveState::Failed;
    GetWorldTimerManager().ClearTimer(NextWaveTimerHandle);
    if (auto* Controller = Cast<ARaidIsComingPlayerController>(GetWorld()->GetFirstPlayerController()))
    {
        Controller->OpenPauseMenu(Reason, false);
    }
}

// WAVE REWARD

void AWaveManager::GrantWaveCompletionReward()
{
    UWorld* World = GetWorld();

    if (!World)
    {
        return;
    }

    AGameBalanceManager* Balance =
        AGameBalanceManager::GetBalanceManager(this);

    if (!IsValid(Balance))
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[WaveManager] Wave reward skipped: GameBalanceManager not found"));
        return;
    }

    const int32 Reward = FMath::Max(
        0,
        Balance->General.WaveCompletionReward
    );

    if (Reward <= 0)
    {
        return;
    }

    APlayerController* PlayerController =
        World->GetFirstPlayerController();

    if (!IsValid(PlayerController))
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[WaveManager] Wave reward failed: PlayerController not found"));
        return;
    }

    URICMoneyComponent* MoneyComponent =
        PlayerController->FindComponentByClass<URICMoneyComponent>();

    if (!IsValid(MoneyComponent))
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[WaveManager] Wave reward failed: MoneyComponent not found on PlayerController"));
        return;
    }

    const int32 AddedMoney =
        MoneyComponent->AddMoney(Reward);

    UE_LOG(LogTemp, Warning,
        TEXT("[WaveManager] Wave %d reward | Configured: %d | Added: %d | Balance: %d"),
        GetCurrentWaveNumber(),
        Reward,
        AddedMoney,
        MoneyComponent->CurrentMoney);
}

// CHECK WAVE COMPLETION

void AWaveManager::CheckWaveCompletion()
{
    if (!bSpawningFinished ||
        AliveEnemies > 0 ||
        WaveState != EWaveState::InProgress)
    {
        return;
    }

    TGuardValue<bool> EventGuard(
        bDispatchingWaveEvents, true);

    // Set the completed state first to prevent
    // duplicate rewards from repeated callbacks.
    WaveState = EWaveState::Completed;

    GetWorldTimerManager().ClearTimer(
        NextWaveTimerHandle);

    const bool bLastWave =
        CurrentWaveIndex >= GetTotalWaves() - 1;

    LevelPhase = bLastWave
        ? ERICLevelPhase::Completed
        : ERICLevelPhase::Wave;

    UE_LOG(LogTemp, Warning,
        TEXT("[WaveManager] Wave %d completed!"),
        GetCurrentWaveNumber());

    // Give the player gold before broadcasting
    // the wave completion event.
    GrantWaveCompletionReward();

    OnWaveCompleted.Broadcast(
        GetCurrentWaveNumber());

    if (bLastWave)
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[WaveManager] ALL WAVES COMPLETED!"));

        OnAllWavesCompleted.Broadcast();
        return;
    }

    const float Delay =
        FMath::Max(0.1f, TimeBetweenWaves);

    GetWorldTimerManager().SetTimer(
        NextWaveTimerHandle,
        this,
        &AWaveManager::StartNextWaveInternal,
        Delay,
        false
    );

    UE_LOG(LogTemp, Log,
        TEXT("[WaveManager] Wave %d will start "
            "automatically in %.2f seconds."),
        GetCurrentWaveNumber() + 1,
        Delay);
}

// GETTERS

int32 AWaveManager::GetCurrentWaveNumber() const
{
    return CurrentWaveIndex + 1;
}

int32 AWaveManager::GetTotalWaves() const
{
    return WaveCountLimit > 0 ? FMath::Min(WaveCountLimit, Waves.Num()) : Waves.Num();
}
