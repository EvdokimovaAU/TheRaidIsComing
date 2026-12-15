
#include "AI/ArcherTowerAI.h"
#include "RICSoundEffects.h"
#include "AI/ProjectileArcher.h"
#include "AI/AIBase.h"

#include "AI/EnemyAI.h"

#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"

AArcherTowerAI::AArcherTowerAI()
{
    PrimaryActorTick.bCanEverTick = false;

    AttackRange = 500.0f;
    DetectionRadius = 500.0f;

    Damage = 10.0f;
    AttackCooldown = 2.5f;
}

void AArcherTowerAI::BeginPlay()
{
    Super::BeginPlay();

    if (AGameBalanceManager* Balance =
        AGameBalanceManager::GetBalanceManager(this))
    {
        const FTowerBalanceSettings& Settings =
            Balance->ArcherTower;

        MaxHP = FMath::Max(1.0f, Settings.MaxHealth);
        CurrentHP = MaxHP;

        Damage = FMath::Max(0.0f, Settings.Damage);
        AttackRange = FMath::Max(0.0f, Settings.AttackRange);
        DetectionRadius = AttackRange;
        AttackCooldown = FMath::Max(0.01f, Settings.AttackCooldown);
        TargetCheckInterval = FMath::Max(0.01f, Settings.TargetCheckInterval);
    }

    NextShotTime = 0.0f;

    GetWorldTimerManager().SetTimer(
        TargetCheckTimer,
        this,
        &AArcherTowerAI::UpdateTower,
        FMath::Max(TargetCheckInterval, 0.01f),
        true
    );
}

void AArcherTowerAI::SetProjectileSpawnPoint(
    USceneComponent* NewSpawnPoint)
{
    ProjectileSpawnPoint = NewSpawnPoint;
}

void AArcherTowerAI::SetIlluminationActor(AActor* NewActor)
{
    IlluminationActor = NewActor;
}

void AArcherTowerAI::UpdateTower()
{
    if (!IsAlive())
    {
        GetWorldTimerManager().ClearTimer(TargetCheckTimer);
        return;
    }

    FindTarget();

    UWorld* World = GetWorld();

    if (!World)
    {
        return;
    }

    const float CurrentTime = World->GetTimeSeconds();

    if (CurrentTime < NextShotTime)
    {
        return;
    }

    if (!CanAttack())
    {
        return;
    }

    Attack();
}

void AArcherTowerAI::Attack()
{
    UWorld* World = GetWorld();

    if (!World || !IsAlive())
    {
        return;
    }

    const float CurrentTime = World->GetTimeSeconds();

    if (CurrentTime < NextShotTime)
    {
        return;
    }

    if (!CanAttack() || !CanTargetEnemy(Cast<AEnemyAI>(Target.Get())))
    {
        return;
    }

    if (!ProjectileClass)
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[ArcherTower] ProjectileClass is NULL"));
        return;
    }

    if (!IsValid(ProjectileSpawnPoint))
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[ArcherTower] ProjectileSpawnPoint is NULL"));
        return;
    }

    AAIBase* EnemyTarget = Target.Get();

    if (!IsValid(EnemyTarget) || !EnemyTarget->IsAlive())
    {
        return;
    }

    const FVector SpawnLocation =
        ProjectileSpawnPoint->GetComponentLocation();

    const FRotator SpawnRotation =
        ProjectileSpawnPoint->GetComponentRotation();

    FActorSpawnParameters SpawnParams;
    SpawnParams.Owner = this;
    SpawnParams.SpawnCollisionHandlingOverride =
        ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

    AProjectileArcher* Arrow =
        World->SpawnActor<AProjectileArcher>(
            ProjectileClass,
            SpawnLocation,
            SpawnRotation,
            SpawnParams
        );

    if (!IsValid(Arrow))
    {
        UE_LOG(LogTemp, Error,
            TEXT("[ArcherTower] Arrow spawn failed"));
        return;
    }

    RICSoundEffects::PlayAt(*this, RICSoundEffects::EEffect::ArrowShot);
    Arrow->InitializeProjectile(EnemyTarget, Damage);

    const float Distance = FVector::Dist(
        SpawnLocation,
        EnemyTarget->GetActorLocation()
    );

    const float FlightTime = FMath::Max(
        Distance / FMath::Max(Arrow->FlightSpeed, 1.0f),
        0.05f
    );

    const float ShotDelay = FMath::Max(
        FMath::Max(AttackCooldown, 0.01f),
        FlightTime * 0.85f
    );

    NextShotTime = CurrentTime + ShotDelay;

    UE_LOG(LogTemp, Log,
        TEXT("[ArcherTower] Shot fired: %s"),
        *GetName());
}

void AArcherTowerAI::EndPlay(
    const EEndPlayReason::Type EndPlayReason)
{
    GetWorldTimerManager().ClearTimer(TargetCheckTimer);

    Super::EndPlay(EndPlayReason);
}
