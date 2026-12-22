#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "AI/ArcherTowerAI.h"
#include "AI/MageTowerAI.h"
#include "AI/EnemyTorchbearerAI.h"
#include "AI/EnemySwordsmanAI.h"
#include "AI/ProjectileArcher.h"
#include "AI/MageProjectile.h"
#include "EngineUtils.h"
#include "Lighting/DayNightManager.h"
#include "Lighting/Searchlight.h"
#include "Components/SpotLightComponent.h"
#include "Tests/AutomationEditorCommon.h"
#include "Misc/AutomationTest.h"
#include "Engine/World.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNightTowerTargetTest, "RaidIsComing.AI.NightTowerTarget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNightTowerTargetTest::RunTest(const FString& Parameters)
{
    UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
    auto* Cycle = World->SpawnActor<ADayNightManager>();
    Cycle->LightingMode = ERICLightingMode::PermanentNight;
    auto* Light = World->SpawnActor<ASearchlight>();
    Light->DayNightManager = Cycle;
    Light->bFollowMouseCursor = false;
    Light->SetActivationRequested(true);
    Light->SpotLight->SetWorldLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
    Light->SpotLight->SetOuterConeAngle(40.f);

    auto* Enemy = World->SpawnActor<AEnemySwordsmanAI>(FVector(-500, 0, 0), FRotator::ZeroRotator);
    auto* Torchbearer = World->SpawnActor<AEnemyTorchbearerAI>(FVector(-500, 200, 0), FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Swordsman spawned"), Enemy) ||
        !TestNotNull(TEXT("Torchbearer spawned"), Torchbearer)) return false;

    auto CheckShots = [&](int32 Expected)
    {
        int32 Arrows = 0, Spells = 0;
        for (TActorIterator<AProjectileArcher> It(World); It; ++It) ++Arrows;
        for (TActorIterator<AMageProjectile> It(World); It; ++It) ++Spells;
        TestEqual(TEXT("Arrows fired"), Arrows, Expected);
        TestEqual(TEXT("Mage projectiles fired"), Spells, Expected);
    };

    // Fresh towers in each phase can fire immediately, independently of the first pair's cooldown.
    constexpr float BeamYaw[] = {0.f, 180.f, 90.f};
    for (int32 Phase = 0; Phase < 3; ++Phase)
    {
        const bool bTargetInLight = Phase == 1;
        Light->SpotLight->SetWorldRotation(FRotator(0, BeamYaw[Phase], 0));
        const float Y = Phase * 200.f;
        auto* Archer = World->SpawnActor<AArcherTowerAI>(FVector(500, Y, 0), FRotator::ZeroRotator);
        auto* Mage = World->SpawnActor<AMageTowerAI>(FVector(700, Y, 0), FRotator::ZeroRotator);
        if (!TestNotNull(TEXT("Archer tower spawned"), Archer) || !TestNotNull(TEXT("Mage tower spawned"), Mage))
            return false;
        Archer->DispatchBeginPlay();
        Mage->DispatchBeginPlay();
        Archer->DetectionRadius = Mage->DetectionRadius = Archer->AttackRange = Mage->AttackRange = 2000.f;
        Archer->ProjectileClass = AProjectileArcher::StaticClass();
        Mage->ProjectileClass = AMageProjectile::StaticClass();
        Archer->SetProjectileSpawnPoint(Archer->GetRootComponent());
        Mage->SetProjectileSpawnPoint(Mage->GetRootComponent());

        TestEqual(TEXT("Swordsman is only illuminated during the middle phase"), Light->IsActorIlluminated(Enemy), bTargetInLight);
        if (Phase == 0)
            TestTrue(TEXT("Beam illuminates tower"), Light->IsActorIlluminated(Archer));
        if (bTargetInLight)
        {
            auto* EdgeEnemy = World->SpawnActor<AEnemySwordsmanAI>(FVector(-500, -260, 0), FRotator::ZeroRotator);
            if (!TestNotNull(TEXT("Enemy at range boundary"), EdgeEnemy)) return false;
            EdgeEnemy->RouteProgress = Enemy->RouteProgress + 1.f;
            TestTrue(TEXT("Boundary enemy is illuminated"), Light->IsActorIlluminated(EdgeEnemy));
            for (APlayerAI* Tower : {static_cast<APlayerAI*>(Archer), static_cast<APlayerAI*>(Mage)})
            {
                Tower->AttackRange = FVector::Distance(Tower->GetActorLocation(), EdgeEnemy->GetActorLocation()) - 10.f;
                Tower->DetectionRadius = Tower->AttackRange;
                TestTrue(TEXT("Boundary enemy capsule intersects detection sphere"),
                    Tower->FindEnemiesInRadius().Contains(EdgeEnemy));
            }
        }

        Archer->FindTarget();
        Mage->FindTarget();
        AEnemyAI* Expected = bTargetInLight ? Enemy : nullptr;
        if (Phase == 0)
            Expected = Torchbearer;
        TestTrue(TEXT("Both towers select illuminated enemies or torchbearers"), Archer->Target == Expected && Mage->Target == Expected);
        Archer->Target = Mage->Target = Enemy;
        Archer->Attack();
        Mage->Attack();
        CheckShots(Phase == 0 ? 0 : 2);

        if (Phase == 0)
        {
            Archer->Target = Mage->Target = Torchbearer;
            Archer->Attack();
            Mage->Attack();
            CheckShots(1);
            Torchbearer->Destroy();
        }
        else if (Phase == 2)
        {
            Light->Destroy();
            auto* UnlitTorchbearer = World->SpawnActor<AEnemyTorchbearerAI>(FVector(-500, 200, 0), FRotator::ZeroRotator);
            if (!TestNotNull(TEXT("Torchbearer spawned without searchlights"), UnlitTorchbearer)) return false;

            Archer->FindTarget();
            Mage->FindTarget();
            TestTrue(TEXT("Both towers select a torchbearer without searchlights"), Archer->Target == UnlitTorchbearer && Mage->Target == UnlitTorchbearer);
            Archer->Attack();
            Mage->Attack();
            CheckShots(3);
        }
    }
    return true;
}
#endif
