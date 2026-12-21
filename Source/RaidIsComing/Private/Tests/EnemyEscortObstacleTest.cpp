#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Misc/AutomationTest.h"
#include "AI/EnemyMageAI.h"
#include "AI/EnemySwordsmanAI.h"
#include "AI/EnemyTorchbearerAI.h"
#include "AI/EnemyBarrier.h"
#include "AI/BurningComponent.h"
#include "AI/EnemySpawner.h"
#include "AI/WaveManager.h"
#include "AI/EnemyCombatNavigation.h"
#include "Construction/RICBuilding.h"
#include "AIController.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavigationSystem.h"
#include "NavigationData.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavMesh/NavMeshBoundsVolume.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyEscortObstacleTest,
    "RaidIsComing.AI.EscortObstacle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEnemyEscortObstacleTest::RunTest(const FString& Parameters)
{
    // Отдельный тестовый мир.
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Test world"), World)) return false;
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    struct FCleanup
    {
        UWorld* World;
        ~FCleanup()
        {
            World->BeginTearingDown();
            World->EndPlay(EEndPlayReason::Quit);
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
        }
    } Cleanup{World};
    auto* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!TestNotNull(TEXT("Collision fixture mesh"), Cube)) return false;
    auto* Floor = World->SpawnActor<AStaticMeshActor>();
    Floor->GetStaticMeshComponent()->SetStaticMesh(Cube);
    Floor->SetActorScale3D(FVector(20.f, 12.f, 0.2f));
    Floor->SetActorLocation(FVector(0.f, 0.f, -10.f));
    Floor->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));

    auto* Bounds = World->SpawnActor<ANavMeshBoundsVolume>();
    auto* BoundsBox = NewObject<UBoxComponent>(Bounds);
    BoundsBox->SetBoxExtent(FVector(1000.f, 600.f, 400.f));
    BoundsBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    BoundsBox->SetCanEverAffectNavigation(false);
    BoundsBox->RegisterComponent();
    BoundsBox->AttachToComponent(Bounds->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
    Bounds->AddInstanceComponent(BoundsBox);

    auto* Wall = World->SpawnActor<ARICBuilding>();
    Wall->BuildingType = ERICBuildingType::Barrier;
    Wall->BuildingMesh->SetStaticMesh(Cube);
    Wall->SetActorScale3D(FVector(1.f, 14.f, 4.f));
    Wall->SetActorLocation(FVector(0.f, 0.f, 200.f));
    Wall->SetCanBeDamaged(true);
    Wall->CurrentHP = Wall->MaxHP = 10000.f;

    FNavigationSystem::AddNavigationSystemToWorld(*World, FNavigationSystemRunMode::GameMode);
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
    if (!TestNotNull(TEXT("Navigation system"), Nav)) return false;
    Nav->OnNavigationBoundsUpdated(Bounds);
    Nav->Build();
    for (ANavigationData* Data : Nav->NavDataSet) if (Data) Data->EnsureBuildCompletion();

    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Mage = World->SpawnActor<AEnemyMageAI>(FVector(-450.f, 0.f, 100.f), FRotator::ZeroRotator, Spawn);
    auto* First = World->SpawnActor<AEnemySwordsmanAI>(FVector(-400.f, -100.f, 100.f), FRotator::ZeroRotator, Spawn);
    auto* Second = World->SpawnActor<AEnemySwordsmanAI>(FVector(-400.f, 100.f, 100.f), FRotator::ZeroRotator, Spawn);
    Mage->BarrierClass = AEnemyBarrier::StaticClass();
    Mage->SpawnDefaultController(); First->SpawnDefaultController(); Second->SpawnDefaultController();
    First->TryAssignEscortMage(Mage); Second->TryAssignEscortMage(Mage);
    Mage->EscortGroup = {First, Second};
    Mage->JoinedEscort.Add(First); Mage->JoinedEscort.Add(Second);
    Mage->FollowedSwordsman = First;
    Mage->Barrier();
    Mage->RemoveBarrierInternal(false);
    Mage->bBarrierRemovalForCombat = true;
    Mage->UpdateGroupCombatState();
    TestTrue(TEXT("Abandoned combat allows the mage to cast a new dome"), Mage->CanCreateBarrier());
    Mage->Barrier();
    TestTrue(TEXT("Mage restores the dome after combat is abandoned"), Mage->HasActiveBarrier());

    TestFalse(TEXT("Separate NavMesh islands do not count as a complete path"),
        EnemyCombatNavigation::HasCompletePath(Mage, FVector(500.f, 0.f, 0.f)));
    FVector Approach;
    if (!TestTrue(TEXT("Wall has an approach on the current island"),
        EnemyCombatNavigation::FindApproach(Mage, Wall, Mage->WallAttackDistance, Approach))) return false;
    TestTrue(TEXT("Approach stays on near side"), Approach.X < -50.f);
    TestFalse(TEXT("Collision distance rejects remote attacks"),
        EnemyCombatNavigation::CanAttack(Mage, Wall, Mage->WallAttackDistance));
    const FVector FirstStart = First->GetActorLocation();
    const float Radius = First->GetCapsuleComponent()->GetScaledCapsuleRadius();
    First->SetActorLocation(FVector(-50.f - Radius - 20.f, 0.f, 100.f));
    TestTrue(TEXT("Swordsman can strike a broad face within reach"),
        EnemyCombatNavigation::CanAttack(First, Wall, First->WallAttackDistance));
    First->SetActorLocation(FVector(-50.f - Radius - 44.f, 0.f, 100.f));
    TestFalse(TEXT("Swordsman cannot strike across a wide gap"),
        EnemyCombatNavigation::CanAttack(First, Wall, First->WallAttackDistance));
    First->SetActorLocation(FVector(0.f, 700.f + Radius + 20.f, 100.f));
    TestFalse(TEXT("Swordsman cannot strike from the end of an elongated wall"),
        EnemyCombatNavigation::CanAttack(First, Wall, First->WallAttackDistance));
    First->SetActorLocation(FirstStart);
    auto* Torchbearer = World->SpawnActor<AEnemyTorchbearerAI>(FVector(-500.f, 250.f, 100.f),
        FRotator::ZeroRotator, Spawn);
    if (!TestNotNull(TEXT("Torchbearer fixture"), Torchbearer)) return false;
    Wall->BuildingType = ERICBuildingType::Capitol;
    for (auto* Enemy : TArray<AEnemyAI*>{First, Mage, Torchbearer})
    {
        const FVector Start = Enemy->GetActorLocation();
        const float CapsuleRadius = Enemy->GetCapsuleComponent()->GetScaledCapsuleRadius();
        Enemy->SetActorLocation(FVector(-50.f - CapsuleRadius - 44.f, 0.f, 100.f));
        TestFalse(FString::Printf(TEXT("%s cannot reach the Capitol across a gap"), *Enemy->GetName()),
            EnemyCombatNavigation::CanAttack(Enemy, Wall, 500.f));
        Enemy->SetActorLocation(FVector(-50.f - CapsuleRadius - 20.f, 0.f, 100.f));
        TestTrue(FString::Printf(TEXT("%s can reach the Capitol from next to its wall"), *Enemy->GetName()),
            EnemyCombatNavigation::CanAttack(Enemy, Wall, 500.f));
        Enemy->SetActorLocation(Start);
    }
    auto* CapitolFire = NewObject<UBurningComponent>(Wall);
    Wall->AddInstanceComponent(CapitolFire);
    CapitolFire->RegisterComponent();
    Torchbearer->SpawnDefaultController();
    Torchbearer->SetCapitol(Wall);
    Torchbearer->StopMovement();
    Torchbearer->UpdateBehavior();
    TestTrue(TEXT("Idle torchbearer outside fire range requests a melee approach"), Torchbearer->FireTarget.Get() == Wall);
    const auto* TorchController = Cast<AAIController>(Torchbearer->GetController());
    TestTrue(TEXT("Torchbearer starts following a path to the Capitol surface"),
        TorchController && TorchController->GetMoveStatus() == EPathFollowingStatus::Moving);
    TestFalse(TEXT("Torchbearer does not start ignition before reaching the Capitol"), Torchbearer->bPreparingIgnition);
    const FVector OriginalFireGoal = Torchbearer->FireApproachGoal;
    Torchbearer->LastFireApproachProgressTime = World->GetTimeSeconds() - 7.f;
    Torchbearer->NextFireApproachTime = World->GetTimeSeconds();
    Torchbearer->UpdateBehavior();
    TestTrue(TEXT("A stuck torchbearer tries a different ignition position"), Torchbearer->bRetriedFireApproach &&
        Torchbearer->FireTarget.Get() == Wall &&
        FVector::Dist2D(OriginalFireGoal, Torchbearer->FireApproachGoal) >= 40.f);
    Torchbearer->LastFireApproachProgressTime = World->GetTimeSeconds() - 7.f;
    Torchbearer->NextFireApproachTime = World->GetTimeSeconds();
    Torchbearer->UpdateBehavior();
    TestFalse(TEXT("Torchbearer releases the target when both approaches stall"), Torchbearer->FireTarget.IsValid());
    Wall->BuildingType = ERICBuildingType::Barrier;
    Torchbearer->StopMovement();
    Torchbearer->SetActorLocation(FVector(-130.f, 0.f, 100.f));
    Torchbearer->FireTarget.Reset();
    Torchbearer->NextFireApproachTime = 0.f;
    Torchbearer->FireRange = 1.f;
    TestTrue(TEXT("Torchbearer can initially detect the wall"), Torchbearer->FindWallAhead() == Wall);
    Torchbearer->StartIgnition(Wall);
    TestTrue(TEXT("Unreachable wall is temporarily rejected by the torchbearer"), Torchbearer->RejectedFireWalls.Contains(Wall));
    TestNull(TEXT("Torchbearer skips the rejected wall on its next search"), Torchbearer->FindWallAhead());
    Torchbearer->Destroy();

    // A joined ally may be waiting because of the preceding cast. It must not
    // deadlock the group approach, which takes over the waiting state.
    Second->WaitForMage(Mage);
    Second->OnObstacleDetected(Wall);
    TestFalse(TEXT("Only the leader proposes an escort target"), Second->IsAttackingWall());
    const float InitialHP = Wall->CurrentHP;
    First->Capitol = Wall;
    First->WallAttackDecisions.Add(Wall, false);
    if (TestTrue(TEXT("An alternate route exists for the bypass decision"), First->HasFreePathToCapitol()))
    {
        First->OnObstacleDetected(Wall);
        First->OnObstacleDetected(Wall);
        TestFalse(TEXT("A cached bypass decision does not become an attack on the next check"), First->IsAttackingWall());
    }
    First->Capitol = nullptr;
    First->NextCapitolRouteCheck = 0.f;
    First->WallAttackDecisions.Add(Wall, true);
    First->OnObstacleDetected(Wall);
    if (!TestTrue(TEXT("Leader proposes the detected wall"), First->TargetWall.Get() == Wall)) return false;
    TestFalse(TEXT("Leader proposal cannot authorize damage"), First->IsEscortWallAttackAuthorized());
    First->AttackWall();
    TestEqual(TEXT("Proposal alone leaves the wall untouched"), Wall->CurrentHP, InitialHP);
    Mage->UpdateCombat();
    if (!TestTrue(TEXT("Mage commits the proposed wall"), Mage->EscortStagingWall.Get() == Wall)) return false;
    TestEqual(TEXT("One reserved attack position per member"), Mage->ObstacleSlots.Num(), 3);
    TestFalse(TEXT("Joined waiting state cleared on approach"), Second->IsWaitingForMage());
    Mage->RemoveBarrierInternal(true);
    Mage->NextBarrierTime = World->GetTimeSeconds();
    Mage->UpdateObstacleAction();
    TestTrue(TEXT("A dome lost during staging can be restored before attacking"), Mage->HasActiveBarrier());
    TestFalse(TEXT("Replacing the dome does not authorize sword damage"), First->IsEscortWallAttackAuthorized());
    First->AttackWall();
    TestEqual(TEXT("No damage before group authorization"), Wall->CurrentHP, InitialHP);
    Second->MovementSpeed = Mage->NormalMovementSpeed * 0.5f;
    Mage->UpdateObstacleAction();
    const float GroupSpeed = Mage->GetEscortMovementSpeed();
    TestEqual(TEXT("The slower swordsman sets the group's speed"), GroupSpeed, Second->MovementSpeed);
    for (const auto& Slot : Mage->ObstacleSlots)
        TestTrue(TEXT("No escort member can approach the wall faster than the slowest swordsman"),
            Slot.Member->GetCharacterMovement()->MaxWalkSpeed <= GroupSpeed);

    // Set fixture transforms to the verified destinations to exercise readiness
    // transitions independently of animation and character acceleration.
    for (int32 Index = 0; Index < Mage->ObstacleSlots.Num() - 1; ++Index)
    {
        const auto& Slot = Mage->ObstacleSlots[Index];
        auto* Member = Slot.Member.Get();
        Member->SetActorLocation(Slot.Destination + FVector(0.f, 0.f,
            Member->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
    }
    Mage->UpdateObstacleAction();
    TestTrue(TEXT("Barrier remains until last member arrives"), Mage->HasActiveBarrier());
    TestEqual(TEXT("No premature group damage"), Wall->CurrentHP, InitialHP);
    const auto& Last = Mage->ObstacleSlots.Last();
    Last.Member->SetActorLocation(Last.Destination + FVector(0.f, 0.f,
        Last.Member->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
    Mage->UpdateObstacleAction();
    TestFalse(TEXT("Barrier removed for group attack"), Mage->HasActiveBarrier());
    TestTrue(TEXT("Group begins damage after readiness"), Wall->CurrentHP < InitialHP);
    TestTrue(TEXT("Mage joins the swordsmen in attacking the wall"), Mage->bAttacking);
    TestTrue(TEXT("Second swordsman authorized"), Second->IsEscortWallAttackAuthorized());

    const FVector MageAttackPosition = Mage->GetActorLocation();
    Mage->SetActorLocation(MageAttackPosition - FVector(150.f, 0.f, 0.f));
    Mage->PerformAttack();
    TestFalse(TEXT("Mage stops attacking after leaving melee reach"), Mage->bAttacking);
    Mage->SetActorLocation(MageAttackPosition);
    const float BeforeResumedAttack = Wall->CurrentHP;
    Mage->UpdateObstacleAction();
    TestTrue(TEXT("Mage resumes damaging the wall after returning to its slot"), Wall->CurrentHP < BeforeResumedAttack);

    Mage->ResetObstacleAction(TEXT("testing limited attack positions"), false);
    Mage->Barrier();
    Second->WallAttackDistance = 1.f;
    if (!TestTrue(TEXT("Escort can stage when one swordsman cannot take an attack position"),
        Mage->BeginObstacleAction(Wall))) return false;
    const auto* WaitingSlot = Mage->ObstacleSlots.FindByPredicate([Second](const auto& Slot)
    {
        return Slot.Member.Get() == Second;
    });
    TestTrue(TEXT("Swordsman without a usable attack position gets a waiting position"),
        WaitingSlot && !WaitingSlot->bCanAttackWall);
    for (const auto& Slot : Mage->ObstacleSlots)
        Slot.Member->SetActorLocation(Slot.Destination + FVector::UpVector *
            Slot.Member->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
    Mage->UpdateObstacleAction();
    TestTrue(TEXT("Available attackers engage while their companion waits"), Mage->bAttacking);
    TestFalse(TEXT("Waiting swordsman is never allowed to hit from afar"), Second->IsEscortWallAttackAuthorized());

    Mage->ResetObstacleAction(TEXT("testing recovery without a Capitol route"), false);
    Second->WallAttackDistance = First->WallAttackDistance;
    auto* BlockedCapitol = World->SpawnActor<ARICBuilding>(FVector(500.f, 0.f, 100.f), FRotator::ZeroRotator, Spawn);
    BlockedCapitol->BuildingType = ERICBuildingType::Capitol;
    BlockedCapitol->BuildingMesh->SetStaticMesh(Cube);
    BlockedCapitol->SetCanBeDamaged(true);
    BlockedCapitol->CurrentHP = BlockedCapitol->MaxHP = 1000.f;
    Mage->SetCapitol(BlockedCapitol);
    First->SetCapitol(BlockedCapitol);
    Second->SetCapitol(BlockedCapitol);
    Mage->UpdateEscortMarch();
    TestTrue(TEXT("Escort falls back to an accessible wall when the Capitol has no route"),
        Mage->EscortStagingWall.Get() == Wall);

    First->bIsDead = true;
    Mage->RefreshEscortGroup(); Mage->SelectSwordsman();
    TestTrue(TEXT("Survivor becomes leader"), Mage->FollowedSwordsman.Get() == Second);
    Wall->Destroy();
    Mage->UpdateObstacleAction();
    TestFalse(TEXT("Survivor stops wall attack on disappearance"), Second->IsAttackingWall());
    TestTrue(TEXT("Group held for restoration"), Mage->OwnsEscortMovement());
    Mage->UpdateObstacleAction();
    TestTrue(TEXT("Dome restored"), Mage->HasActiveBarrier());
    TestTrue(TEXT("Mage retains movement control when the group resumes"), Mage->OwnsEscortMovement());
    TestFalse(TEXT("Survivor released from waiting once the dome is restored"), Second->IsWaitingForMage());
    Mage->ReleaseEscortGroup();
    TestFalse(TEXT("Mage release frees survivor"), Second->HasEscortMage());

    auto* Spawner = World->SpawnActor<AEnemySpawner>();
    Spawner->WaveManager = World->SpawnActor<AWaveManager>();
    Spawner->Capitol = World->SpawnActor<ARICBuilding>(FVector(-150.f, -300.f, 100.f), FRotator::ZeroRotator, Spawn);
    Spawner->MageClass = AEnemyMageAI::StaticClass();
    Spawner->SwordsmanClass = AEnemySwordsmanAI::StaticClass();
    Spawner->SpawnSearchRadius = 25.f;
    auto* SpawnPoint = World->SpawnActor<ATargetPoint>(FVector(-650.f, 300.f, 0.f), FRotator::ZeroRotator, Spawn);
    Second->SetActorLocation(FVector(-150.f, -300.f, 100.f));
    FActiveSpawnGroup Group;
    Group.SpawnPoint = SpawnPoint;
    Group.RemainingMages = 1;
    Group.RemainingSwordsmen = 1;
    TestFalse(TEXT("A site too small for a pair leaves both enemies queued"), Spawner->TrySpawnFromGroup(Group));
    TestEqual(TEXT("Failed placement leaves no registered enemies"), Spawner->RegisteredEnemies.Num(), 0);
    TestEqual(TEXT("Mage remains queued"), Group.RemainingMages, 1);
    TestEqual(TEXT("Swordsman remains queued"), Group.RemainingSwordsmen, 1);

    auto* OccupiedPoint = World->SpawnActor<ATargetPoint>(FVector(-650.f, -350.f, 0.f), FRotator::ZeroRotator, Spawn);
    Group.SpawnPoint = OccupiedPoint;
    Group.RemainingMages = 1;
    auto* SwordCapsule = GetMutableDefault<AEnemySwordsmanAI>()->GetCapsuleComponent();
    const float DefaultSwordRadius = SwordCapsule->GetUnscaledCapsuleRadius();
    const float DefaultSwordHalfHeight = SwordCapsule->GetUnscaledCapsuleHalfHeight();
    SwordCapsule->SetCapsuleSize(600.f, 600.f);
    const bool bSpawnedWithSwordBlocked = Spawner->TrySpawnFromGroup(Group);
    Spawner->ActiveGroups.Add(Group);
    Spawner->bIsSpawning = true;
    Spawner->WaveManager->WaveState = EWaveState::Spawning;
    Spawner->LastSpawnProgressTime = World->GetTimeSeconds();
    Spawner->SpawnNextEnemy();
    TestTrue(TEXT("Temporarily blocked wave keeps both enemies queued for a retry"), Spawner->bIsSpawning &&
        Spawner->HasPendingEnemies() && World->GetTimerManager().IsTimerActive(Spawner->SpawnTimer));
    Spawner->LastSpawnProgressTime = World->GetTimeSeconds() - 60.0;
    AddExpectedError(TEXT("blocked: no enemies spawned within the retry window"));
    Spawner->SpawnNextEnemy();
    SwordCapsule->SetCapsuleSize(DefaultSwordRadius, DefaultSwordHalfHeight);
    TestFalse(TEXT("A blocked swordsman cannot leave its mage unescorted"), bSpawnedWithSwordBlocked);
    TestEqual(TEXT("Blocked swordsman remains queued"), Group.RemainingSwordsmen, 1);
    TestEqual(TEXT("Mage remains queued with blocked swordsman"), Group.RemainingMages, 1);
    TestTrue(TEXT("A permanently blocked wave enters the failed state"),
        Spawner->WaveManager->WaveState == EWaveState::Failed);
    TestFalse(TEXT("A failed wave stops the retry timer"), World->GetTimerManager().IsTimerActive(Spawner->SpawnTimer));

    // Verify the real building Blueprints support the collision query used by
    // both attack positioning and damage, rather than silently relying on AABBs.
    const TCHAR* BuildingClasses[] = {
        TEXT("/Game/Blueprints/Buildings/BP_Barrier.BP_Barrier_C"),
        TEXT("/Game/Blueprints/Buildings/BP_Capitol.BP_Capitol_C")
    };
    for (const TCHAR* Path : BuildingClasses)
    {
        auto* Class = LoadClass<ARICBuilding>(nullptr, Path);
        if (!TestNotNull(FString::Printf(TEXT("Building class %s"), Path), Class)) continue;
        auto* Building = World->SpawnActor<ARICBuilding>(Class, FVector(2500.f, 0.f, 0.f), FRotator::ZeroRotator, Spawn);
        const FBox Box = Building->GetComponentsBoundingBox(true);
        const FVector Probe = Building->BuildingType == ERICBuildingType::Barrier
            ? FVector(Box.GetCenter().X, Box.Max.Y + 100.f, Box.GetCenter().Z)
            : FVector(Box.Max.X + 100.f, Box.GetCenter().Y, Box.GetCenter().Z);
        TInlineComponentArray<UPrimitiveComponent*> Primitives(Building);
        for (auto* Component : Primitives)
        {
            FVector Point;
            AddInfo(FString::Printf(TEXT("%s component=%s enabled=%d pawn=%d closest=%.1f bounds=%s probe=%s"),
                Path, *Component->GetName(), static_cast<int32>(Component->GetCollisionEnabled()),
                static_cast<int32>(Component->GetCollisionResponseToChannel(ECC_Pawn)),
                Component->GetClosestPointOnCollision(Probe, Point),
                *Component->Bounds.ToString(), *Probe.ToString()));
        }
        TestTrue(FString::Printf(TEXT("Actual collision supports surface distance: %s"), Path),
            EnemyCombatNavigation::SurfaceDistance(Probe, Building) < 1000.f);
        Building->Destroy();
    }
    return true;
}
#endif
