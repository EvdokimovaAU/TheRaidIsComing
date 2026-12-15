
#include "AI/MageTowerAI.h"
#include "RICSoundEffects.h"
#include "AI/MageProjectile.h"
#include "AI/AIBase.h"

#include "AI/EnemyAI.h"

#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"

AMageTowerAI::AMageTowerAI()
{
    PrimaryActorTick.bCanEverTick = false;

    AttackRange = 450.0f;
    DetectionRadius = 450.0f;

    Damage = 20.0f;
    AttackCooldown = 3.0f;

    SplashRadius = 200.0f;
    TargetCheckInterval = 0.2f;
}

void AMageTowerAI::BeginPlay()
{
    Super::BeginPlay();

    if (AGameBalanceManager* Balance =
        AGameBalanceManager::GetBalanceManager(this))
    {
        const FTowerBalanceSettings& Settings =
            Balance->MageTower;

        MaxHP = FMath::Max(1.0f, Settings.MaxHealth);
        CurrentHP = MaxHP;

        Damage = FMath::Max(0.0f, Settings.Damage);
        AttackRange = FMath::Max(0.0f, Settings.AttackRange);
        DetectionRadius = AttackRange;
        AttackCooldown = FMath::Max(0.01f, Settings.AttackCooldown);
        TargetCheckInterval = FMath::Max(0.01f, Settings.TargetCheckInterval);
        SplashRadius = FMath::Max(0.0f, Settings.SplashRadius);
    }

    NextShotTime = 0.0f;

    GetWorldTimerManager().SetTimer(
        TargetCheckTimer,
        this,
        &AMageTowerAI::UpdateTower,
        FMath::Max(TargetCheckInterval, 0.01f),
        true
    );
}

void AMageTowerAI::SetProjectileSpawnPoint(
    USceneComponent* NewSpawnPoint)
{
    ProjectileSpawnPoint = NewSpawnPoint;
}

void AMageTowerAI::SetIlluminationActor(AActor* NewActor)
{
    IlluminationActor = NewActor;
}

void AMageTowerAI::UpdateTower()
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

void AMageTowerAI::Attack()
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
            TEXT("[MageTower] ProjectileClass is NULL"));
        return;
    }

    if (!IsValid(ProjectileSpawnPoint))
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[MageTower] ProjectileSpawnPoint is NULL"));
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

    AMageProjectile* Projectile =
        World->SpawnActor<AMageProjectile>(
            ProjectileClass,
            SpawnLocation,
            SpawnRotation,
            SpawnParams
        );

    if (!IsValid(Projectile))
    {
        UE_LOG(LogTemp, Error,
            TEXT("[MageTower] Projectile spawn failed"));
        return;
    }

    RICSoundEffects::PlayAt(*this, RICSoundEffects::EEffect::BallLightning);
    Projectile->InitializeProjectile(
        EnemyTarget,
        Damage,
        SplashRadius
    );

    const float Distance = FVector::Dist(
        SpawnLocation,
        EnemyTarget->GetActorLocation()
    );

    const float FlightTime = FMath::Max(
        Distance / FMath::Max(Projectile->FlightSpeed, 1.0f),
        0.05f
    );

    const float ShotDelay = FMath::Max(
        FMath::Max(AttackCooldown, 0.01f),
        FlightTime * 0.85f
    );

    NextShotTime = CurrentTime + ShotDelay;
    LastAttackTime = CurrentTime;

    UE_LOG(LogTemp, Log,
        TEXT("[MageTower] Shot fired: %s"),
        *GetName());
}

void AMageTowerAI::EndPlay(
    const EEndPlayReason::Type EndPlayReason)
{
    GetWorldTimerManager().ClearTimer(TargetCheckTimer);

    Super::EndPlay(EndPlayReason);
}
