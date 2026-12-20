#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AI/EnemyBarrier.h"
#include "AI/EnemyMageAI.h"
#include "AI/GameBalanceManager.h"
#include "AI/MageProjectile.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationEditorCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRICMageDamageTest,
    "RaidIsComing.AI.MageDamage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRICMageDamageTest::RunTest(const FString& Parameters)
{
    UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
    if (!TestNotNull(TEXT("Test world"), World)) return false;

    auto* Balance = World->SpawnActor<AGameBalanceManager>();
    auto* Mage = World->SpawnActor<AEnemyMageAI>();
    auto* Barrier = World->SpawnActor<AEnemyBarrier>();
    if (!TestNotNull(TEXT("Balance"), Balance) ||
        !TestNotNull(TEXT("Mage"), Mage) ||
        !TestNotNull(TEXT("Barrier"), Barrier)) return false;

    Balance->Mage.MaxHealth = 160.f;
    Balance->Mage.BarrierHealth = 24.f;
    Balance->General.BarrierDamageMultiplier = 0.5f;
    Mage->DispatchBeginPlay();
    TestEqual(TEXT("Mage starts with level HP"), Mage->CurrentHP, 160.f);
    TestEqual(TEXT("Mage receives level barrier HP"), Mage->BarrierHP, 24.f);
    Barrier->AttachToMage(Mage);
    Barrier->ActivateBarrier(Mage->BarrierHP, 0.f);

    auto FireAtMage = [&](float Radius = 0.f)
    {
        const FVector SpawnLocation = Mage->GetActorLocation() + FVector(20.f, 0.f, 0.f);
        auto* Projectile = World->SpawnActor<AMageProjectile>(SpawnLocation, FRotator::ZeroRotator);
        if (!TestNotNull(TEXT("Projectile"), Projectile)) return;
        Projectile->HitRadius = 40.f;
        Projectile->InitializeProjectile(Mage, 30.f, Radius);
        Projectile->Tick(0.f);
    };

    const FVector Origin = Mage->GetActorLocation();
    auto* Nearby = World->SpawnActor<AEnemyMageAI>(Origin + FVector(120, 0, 0), FRotator::ZeroRotator);
    auto* Outside = World->SpawnActor<AEnemyMageAI>(Origin + FVector(320, 0, 0), FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Nearby enemy"), Nearby) || !TestNotNull(TEXT("Outside enemy"), Outside)) return false;
    const float NearbyHP = Nearby->CurrentHP;
    const float OutsideHP = Outside->CurrentHP;
    FireAtMage(280.f);
    TestEqual(TEXT("Second enemy shares barrier protection"), Nearby->CurrentHP, NearbyHP);
    TestEqual(TEXT("First shot damages barrier with level multiplier"), Barrier->CurrentBarrierHP, 9.f);
    TestEqual(TEXT("Barrier protects mage"), Mage->CurrentHP, 160.f);
    FireAtMage();
    TestEqual(TEXT("Second shot drains barrier HP"), Barrier->CurrentBarrierHP, 0.f);
    TestFalse(TEXT("Barrier is inactive at zero HP"), Barrier->IsBarrierActive());
    TestEqual(TEXT("Breaking shot is absorbed"), Mage->CurrentHP, 160.f);
    FireAtMage();
    TestEqual(TEXT("Next shot damages mage with zero splash radius"), Mage->CurrentHP, 130.f);
    TestEqual(TEXT("Zero radius excludes nearby enemy"), Nearby->CurrentHP, NearbyHP);
    Nearby->SetActorEnableCollision(false);
    FireAtMage(280.f);
    TestEqual(TEXT("Nearby enemy without query collision hit once"), Nearby->CurrentHP, NearbyHP - 30.f);
    TestEqual(TEXT("Overlapping capsule with center outside splash is excluded"), Outside->CurrentHP, OutsideHP);
    auto* OverlappingBarrier = World->SpawnActor<AEnemyBarrier>(Origin, FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Overlapping barrier"), OverlappingBarrier)) return false;
    Barrier->ActivateBarrier(24.f, 0.f);
    OverlappingBarrier->ActivateBarrier(24.f, 0.f);

    AEnemyBarrier* FirstBarrier = nullptr;
    for (TActorIterator<AEnemyBarrier> It(World); It; ++It)
    {
        if (It->ContainsLocation(Origin))
        {
            FirstBarrier = *It;
            break;
        }
    }
    if (!TestNotNull(TEXT("First barrier at equal distance"), FirstBarrier)) return false;
    AEnemyBarrier* RemainingBarrier = FirstBarrier == Barrier ? OverlappingBarrier : Barrier;
    FireAtMage();
    TestEqual(TEXT("Equal-distance barriers preserve the original tie order"), FirstBarrier->CurrentBarrierHP, 9.f);
    TestEqual(TEXT("Second barrier is untouched"), RemainingBarrier->CurrentBarrierHP, 24.f);
    FirstBarrier->Destroy();
    FireAtMage();
    TestEqual(TEXT("A destroyed barrier no longer intercepts the hit"), RemainingBarrier->CurrentBarrierHP, 9.f);

    RemainingBarrier->Destroy();
    auto* InFlight = World->SpawnActor<AMageProjectile>(Origin - FVector(500, 0, 0), FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Projectile in flight"), InFlight)) return false;
    InFlight->InitializeProjectile(Mage, 15.f, 200.f);
    const float NearbyBeforeImpact = Nearby->CurrentHP;
    Mage->ReceiveDamage(Mage->CurrentHP);
    TestTrue(TEXT("Lethal damage completes mage death handling"), Mage->bIsDead);
    InFlight->Tick(100.f);
    TestEqual(TEXT("Projectile hits nearby enemy after its target dies"), Nearby->CurrentHP, NearbyBeforeImpact - 15.f);
    return true;
}

#endif
