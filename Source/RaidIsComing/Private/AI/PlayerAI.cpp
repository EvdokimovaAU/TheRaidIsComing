#include "AI/PlayerAI.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "AI/EnemyAI.h"
#include "AI/EnemyTorchbearerAI.h"
#include "Lighting/Searchlight.h"
#include "Lighting/DayNightManager.h"
#include "EngineUtils.h"

#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"

// Конструктор
APlayerAI::APlayerAI()
{
    PrimaryActorTick.bCanEverTick = false;
}

// Начало игры
void APlayerAI::BeginPlay()
{
    Super::BeginPlay();
    for (TActorIterator<ADayNightManager> It(GetWorld()); It; ++It)
    {
        DayNightManager = *It;
        break;
    }
}

// Поиск врагов в радиусе
TArray<AEnemyAI*> APlayerAI::FindEnemiesInRadius()
{
    TArray<AEnemyAI*> Enemies;
    VisitEnemiesInRadius([&Enemies](AEnemyAI* Enemy) { Enemies.Add(Enemy); });
    return Enemies;
}

void APlayerAI::VisitEnemiesInRadius(TFunctionRef<void(AEnemyAI*)> VisitEnemy) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(RIC_FindEnemiesInTowerRadius);

    const UWorld* World = GetWorld();
    if (!World) return;

    TArray<FOverlapResult> Results;

    FCollisionObjectQueryParams ObjectParams;
    ObjectParams.AddObjectTypesToQuery(ECC_Pawn);

    FCollisionQueryParams QueryParams;
    QueryParams.AddIgnoredActor(this);

    World->OverlapMultiByObjectType(
        Results,
        GetActorLocation(),
        FQuat::Identity,
        ObjectParams,
        FCollisionShape::MakeSphere(DetectionRadius),
        QueryParams
    );

    TSet<AEnemyAI*, DefaultKeyFuncs<AEnemyAI*>, TInlineSetAllocator<16>> Seen;
    for (const FOverlapResult& Result : Results)
    {
        AEnemyAI* Enemy = Cast<AEnemyAI>(Result.GetActor());

        if (IsValid(Enemy) && Enemy->IsAlive())
        {
            bool bAlreadySeen;
            Seen.Add(Enemy, &bAlreadySeen);
            if (!bAlreadySeen) VisitEnemy(Enemy);
        }
    }
}

// Выбор приоритетной цели
AEnemyAI* APlayerAI::SelectTarget(
    const TArray<AEnemyAI*>& Enemies)
{
    AEnemyAI* BestTarget = nullptr;
    for (AEnemyAI* Enemy : Enemies)
    {
        ConsiderTarget(Enemy, BestTarget);
    }
    return BestTarget;
}

void APlayerAI::ConsiderTarget(AEnemyAI* Enemy, AEnemyAI*& BestTarget) const
{
    if (!CanTargetEnemy(Enemy) ||
        FVector::DistSquared(GetActorLocation(), Enemy->GetActorLocation()) > FMath::Square(AttackRange))
        return;

    if (!BestTarget || Enemy->RouteProgress > BestTarget->RouteProgress
        || (FMath::IsNearlyEqual(Enemy->RouteProgress, BestTarget->RouteProgress)
            && Enemy->ID < BestTarget->ID))
    {
        BestTarget = Enemy;
    }
}

void APlayerAI::FindTarget()
{
    AEnemyAI* BestTarget = nullptr;
    VisitEnemiesInRadius([this, &BestTarget](AEnemyAI* Enemy) { ConsiderTarget(Enemy, BestTarget); });
    Target = BestTarget;
}

// Реакция на смерть цели
void APlayerAI::OnTargetDied()
{
    Target = nullptr;

    FindTarget();
}

bool APlayerAI::CanTargetEnemy(const AEnemyAI* Enemy) const
{
    if (!IsValid(Enemy) || !Enemy->IsAlive()) return false;
    if (Enemy->IsA<AEnemyTorchbearerAI>()) return true;
    if (!IsValid(DayNightManager) || !DayNightManager->IsNight()) return true;

    for (TActorIterator<ASearchlight> It(GetWorld()); It; ++It)
        if (It->IsActorIlluminated(Enemy)) return true;
    return false;
}
