#include "EnemyBarrierRegistry.h"

#include "AI/EnemyBarrier.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EngineUtils.h"

void UEnemyBarrierRegistry::UpdateBarrier(AEnemyBarrier& Barrier, bool bActive)
{
    const TWeakObjectPtr<AEnemyBarrier> Entry(&Barrier);
    if (bActive)
    {
        ActiveBarriers.AddUnique(Entry);
    }
    else
    {
        ActiveBarriers.RemoveSingleSwap(Entry, EAllowShrinking::No);
    }
}

void UEnemyBarrierRegistry::GetActiveBarriers(UWorld& World, TArray<AEnemyBarrier*>& OutBarriers)
{
    OutBarriers.Reset();
    if (const auto* Registry = World.GetSubsystem<UEnemyBarrierRegistry>())
    {
        const FLevelCollection* Collection = World.GetActiveLevelCollection();
        const ULevel* PersistentLevel = World.PersistentLevel;
        // Keep the legacy iterator's visibility and collection filtering for streamed levels.
        if (PersistentLevel && PersistentLevel->bIsVisible && !PersistentLevel->bIsBeingRemoved
            && (!Collection || !PersistentLevel->GetCachedLevelCollection()
                || PersistentLevel->GetCachedLevelCollection() == Collection
                || PersistentLevel->GetCachedLevelCollection()->GetType() == ELevelCollectionType::StaticLevels))
        {
            bool bOnlyPersistentBarriers = true;
            for (const auto& Entry : Registry->ActiveBarriers)
            {
                if (AEnemyBarrier* Barrier = Entry.Get(); Barrier && Barrier->IsBarrierActive())
                {
                    if (Barrier->GetLevel() != PersistentLevel)
                    {
                        bOnlyPersistentBarriers = false;
                        break;
                    }
                    OutBarriers.Add(Barrier);
                }
            }
            if (bOnlyPersistentBarriers) return;
            OutBarriers.Reset();
        }
    }

    for (TActorIterator<AEnemyBarrier> It(&World); It; ++It)
    {
        if (It->IsBarrierActive()) OutBarriers.Add(*It);
    }
}

AEnemyBarrier* UEnemyBarrierRegistry::FindProtectingBarrier(UWorld& World, const FVector& Location,
    const TArray<AEnemyBarrier*>& ActiveBarriers)
{
    AEnemyBarrier* Closest = nullptr;
    float ClosestDistanceSq = TNumericLimits<float>::Max();
    bool bTied = false;
    for (AEnemyBarrier* Barrier : ActiveBarriers)
    {
        if (!IsValid(Barrier) || !Barrier->ContainsLocation(Location)) continue;

        const float DistanceSq = FVector::DistSquared(Barrier->GetActorLocation(), Location);
        if (DistanceSq < ClosestDistanceSq)
        {
            Closest = Barrier;
            ClosestDistanceSq = DistanceSq;
            bTied = false;
        }
        else if (Closest && DistanceSq == ClosestDistanceSq)
        {
            bTied = true;
        }
    }

    if (bTied)
    {
        // Preserve the previous iteration order for equally distant overlapping barriers.
        for (TActorIterator<AEnemyBarrier> It(&World); It; ++It)
        {
            if (It->ContainsLocation(Location)
                && static_cast<float>(FVector::DistSquared(It->GetActorLocation(), Location)) == ClosestDistanceSq)
            {
                return *It;
            }
        }
    }
    return Closest;
}
