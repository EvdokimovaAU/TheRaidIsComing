#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "EnemyBarrierRegistry.generated.h"

class AEnemyBarrier;

UCLASS()
class UEnemyBarrierRegistry : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    void UpdateBarrier(AEnemyBarrier& Barrier, bool bActive);

    static void GetActiveBarriers(UWorld& World, TArray<AEnemyBarrier*>& OutBarriers);
    static AEnemyBarrier* FindProtectingBarrier(UWorld& World, const FVector& Location,
        const TArray<AEnemyBarrier*>& ActiveBarriers);

private:
    TArray<TWeakObjectPtr<AEnemyBarrier>> ActiveBarriers;
};
