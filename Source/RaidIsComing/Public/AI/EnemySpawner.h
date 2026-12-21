
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"
#include "EnemySpawner.generated.h"

class AWaveManager;
class AEnemyAI;
class ATargetPoint;

struct FActiveSpawnGroup
{
    TWeakObjectPtr<ATargetPoint> SpawnPoint;

    int32 RemainingSwordsmen = 0;
    int32 RemainingMages = 0;
    int32 RemainingTorchbearers = 0;

    bool HasPendingEnemies() const
    {
        return RemainingSwordsmen > 0 ||
            RemainingMages > 0 ||
            RemainingTorchbearers > 0;
    }
};

UCLASS()
class RAIDISCOMING_API AEnemySpawner : public AActor
{
    GENERATED_BODY()

public:
    AEnemySpawner();

protected:
    virtual void BeginPlay() override;

    virtual void EndPlay(
        const EEndPlayReason::Type EndPlayReason
    ) override;

    UPROPERTY(EditInstanceOnly, BlueprintReadOnly,
        Category = "Spawner")
    TObjectPtr<AWaveManager> WaveManager = nullptr;

    UPROPERTY(EditInstanceOnly, BlueprintReadOnly,
        Category = "Spawner")
    TObjectPtr<AActor> Capitol = nullptr;

    UPROPERTY(EditAnywhere, BlueprintReadOnly,
        Category = "Spawner|Enemies")
    TSubclassOf<AEnemyAI> SwordsmanClass;

    UPROPERTY(EditAnywhere, BlueprintReadOnly,
        Category = "Spawner|Enemies")
    TSubclassOf<AEnemyAI> MageClass;

    UPROPERTY(EditAnywhere, BlueprintReadOnly,
        Category = "Spawner|Enemies")
    TSubclassOf<AEnemyAI> TorchbearerClass;

    // Free space BETWEEN capsule surfaces, not centers.
    UPROPERTY(EditAnywhere, BlueprintReadOnly,
        Category = "Spawner|Placement",
        meta = (ClampMin = "0.0"))
    float MinimumSpawnDistance = 10.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly,
        Category = "Spawner|Placement",
        meta = (ClampMin = "0.0"))
    float SpawnSearchRadius = 250.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly,
        Category = "Spawner|Placement",
        meta = (ClampMin = "1"))
    int32 MaxSpawnAttempts = 64;

    UPROPERTY(EditAnywhere, BlueprintReadOnly,
        Category = "Spawner|Placement",
        meta = (ClampMin = "0.01"))
    float RetryInterval = 0.5f;

private:
    friend class FEnemyEscortObstacleTest;
    UFUNCTION()
    void HandleWaveStarted(int32 WaveNumber);

    UFUNCTION()
    void HandleEnemyDied(AEnemyAI* DeadEnemy);

    UFUNCTION()
    void HandleEnemyEndPlay(AActor* Actor, EEndPlayReason::Type Reason);

    void FailSpawning();

    void ApplySpawnBalance();

    void SpawnNextEnemy();

    bool TrySpawnFromGroup(
        FActiveSpawnGroup& Group,
        ATargetPoint* AlternatePoint = nullptr,
        int32 PairPlacementAttempts = 1
    );

    AEnemyAI* SpawnEnemy(
        ATargetPoint* Point,
        TSubclassOf<AEnemyAI> EnemyClass,
        AEnemyAI* Companion = nullptr,
        TConstArrayView<FVector> RejectedLocations = {}
    );

    void RegisterSpawnedEnemy(AEnemyAI* Enemy, int32& RemainingCount);

    bool FindFreeSpawnLocation(
        ATargetPoint* Point,
        TSubclassOf<AEnemyAI> EnemyClass,
        FVector& OutLocation,
        AEnemyAI* Companion,
        TConstArrayView<FVector> RejectedLocations
    ) const;

    bool HasPendingEnemies() const;

    void CompleteSpawning();

    TArray<FActiveSpawnGroup> ActiveGroups;

    TSet<TWeakObjectPtr<AEnemyAI>> RegisteredEnemies;
    TMap<TWeakObjectPtr<ATargetPoint>, int32> NextLaneByEntrance;

    FTimerHandle SpawnTimer;

    int32 NextGroupIndex = 0;

    float CurrentSpawnInterval = 1.5f;

    double LastSpawnProgressTime = 0.0;

    bool bIsSpawning = false;
};
