#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Misc/AutomationTest.h"
#include "Tests/AutomationEditorCommon.h"
#include "AI/EnemyMageAI.h"
#include "AI/EnemySwordsmanAI.h"
#include "AI/EnemyBarrier.h"
#include "AI/WaveManager.h"
#include "AI/EnemyCombatNavigation.h"
#include "Construction/RICBuilding.h"
#include "Construction/RICBuildZone.h"
#include "UI/RICOverheadHealthBar.h"
#include "Lighting/DayNightManager.h"
#include "Lighting/Searchlight.h"
#include "Lighting/SearchlightZone.h"
#include "Engine/World.h"
#include "Engine/TargetPoint.h"
#include "EngineUtils.h"
#include "Editor.h"
#include "NavigationSystem.h"
#include "NavigationData.h"
#include "NavigationPath.h"
#include "ProceduralMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Animation/AnimInstance.h"

class FObserveLevelOneCommand : public IAutomationLatentCommand
{
public:
    explicit FObserveLevelOneCommand(FAutomationTestBase* InTest) : Test(InTest) {}
    virtual bool Update() override
    {
        UWorld* World = GEditor ? GEditor->PlayWorld.Get() : nullptr;
        if (!World) return false;
        if (Start < 0.f)
        {
            Start = World->GetTimeSeconds();
            CheckCapitolFloodlight(World);
            for (TActorIterator<ARICBuilding> It(World); It; ++It)
            {
                if (It->BuildingType != ERICBuildingType::Capitol) continue;
                It->CurrentHP = It->MaxHP = 100000.f;
                const auto* HealthBar = It->FindComponentByClass<URICOverheadHealthBar>();
                if (Test->TestNotNull(TEXT("Capitol owns a health bar"), HealthBar))
                {
                    Test->TestTrue(TEXT("Capitol health is rendered by its overhead widget"), HealthBar->GetSlateWidget().IsValid());
                    Test->TestTrue(TEXT("Capitol health faces the screen"), HealthBar->GetWidgetSpace() == EWidgetSpace::Screen);
                    Test->TestTrue(TEXT("Capitol health bar is centred above the building"),
                        HealthBar->GetAttachParent() == It->GetRootComponent() && HealthBar->GetPivot().X == 0.5);
                    double MeshTop = It->GetActorLocation().Z;
                    TInlineComponentArray<UStaticMeshComponent*> Meshes(*It);
                    for (const auto* Mesh : Meshes)
                        if (IsValid(Mesh) && Mesh->GetStaticMesh()) MeshTop = FMath::Max(MeshTop, Mesh->Bounds.GetBox().Max.Z);
                    Test->TestTrue(TEXT("Capitol health anchor is above the roof"),
                        HealthBar->GetComponentLocation().Z > MeshTop);
                }
            }
            for (TActorIterator<AWaveManager> It(World); It; ++It)
            {
                int32 PairWave = INDEX_NONE;
                for (int32 Index = 0; Index < It->Waves.Num() && PairWave == INDEX_NONE; ++Index)
                    for (const auto& Group : It->Waves[Index].SpawnGroups)
                        if (IsValid(Group.SpawnPoint.Get()) && Group.SwordsmanCount > 0 && Group.MageCount > 0)
                        { PairWave = Index; break; }
                // Balance/wave assets are user-editable. Test the first real
                // paired wave rather than assuming wave one always has a mage.
                if (PairWave == INDEX_NONE)
                {
                    // Добавляем пару во временную PIE-копию волны.
                    for (int32 Index = 0; Index < It->Waves.Num() && PairWave == INDEX_NONE; ++Index)
                        for (auto& Group : It->Waves[Index].SpawnGroups)
                            if (IsValid(Group.SpawnPoint.Get()))
                            {
                                Group.SwordsmanCount = FMath::Max(1, Group.SwordsmanCount);
                                Group.MageCount = FMath::Max(1, Group.MageCount);
                                PairWave = Index;
                                Test->AddInfo(TEXT("Added escort pair to test wave"));
                                break;
                            }
                    if (PairWave == INDEX_NONE)
                    {
                        Test->AddError(TEXT("Level_1 has no configured spawn point for escort scenario"));
                        return true;
                    }
                }
                Test->AddInfo(FString::Printf(TEXT("Level_1 escort scenario uses configured wave %d"), PairWave + 1));
                It->CurrentWaveIndex = PairWave - 1;
                It->StartNextWave();
                break;
            }
        }
        if (!Mage.IsValid())
        {
            for (TActorIterator<AEnemyMageAI> It(World); It; ++It)
            {
                Mage = *It;
                Mage->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
                if (IsValid(Mage->Capitol))
                    Test->TestTrue(TEXT("Spawned mage faces Capitol"), FVector::DotProduct(Mage->GetActorForwardVector(),
                        (Mage->Capitol->GetActorLocation() - Mage->GetActorLocation()).GetSafeNormal2D()) > 0.99f);
                Original = It->FollowedSwordsman;
                Test->TestTrue(TEXT("Level_1 spawn pair bound before first behavior tick"), Original.IsValid());
                if (Original.IsValid() && IsValid(Mage->Capitol))
                    Test->TestTrue(TEXT("Spawned swordsman faces Capitol"), FVector::DotProduct(Original->GetActorForwardVector(),
                        (Mage->Capitol->GetActorLocation() - Original->GetActorLocation()).GetSafeNormal2D()) > 0.99f);
                if (Original.IsValid()) { OriginalStart = Original->GetActorLocation(); LastPosition = OriginalStart; }
                break;
            }
        }
        const float Now = World->GetTimeSeconds();
        if (Mage.IsValid() && Original.IsValid())
        {
            bLostOriginal |= !Original->IsAssignedToMage(Mage.Get());
            bMageAttacked |= Mage->bAttacking;
            if (!bLoggedApproach && Mage->HasActiveBarrier() && !Mage->bCastingBarrier)
            {
                bLoggedApproach = true;
                FVector MageGoal, SwordGoal, BoundsCenter, BoundsExtent;
                auto* Building = Cast<ARICBuilding>(Mage->Capitol.Get());
                const bool bMageGoal = EnemyCombatNavigation::FindApproach(Mage.Get(), Building, Mage->AttackRange, MageGoal);
                const bool bSwordGoal = EnemyCombatNavigation::FindApproach(Original.Get(), Building, Original->AttackRange, SwordGoal);
                Building->GetActorBounds(true, BoundsCenter, BoundsExtent);
                Test->AddInfo(FString::Printf(TEXT("Approach diagnostic mage=%d sword=%d boundsCenter=%s boundsExtent=%s mageCapsule=%.1f/%.1f swordCapsule=%.1f/%.1f"),
                    bMageGoal, bSwordGoal, *BoundsCenter.ToString(), *BoundsExtent.ToString(),
                    Mage->GetCapsuleComponent()->GetScaledCapsuleRadius(), Mage->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(),
                    Original->GetCapsuleComponent()->GetScaledCapsuleRadius(), Original->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
                auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
                FNavLocation Goal;
                if (Nav && Nav->ProjectPointToNavigation(Building->GetActorLocation(), Goal, FVector(600.f, 600.f, 300.f)))
                {
                    auto* Path = Nav->FindPathToLocationSynchronously(World, Mage->GetActorLocation(), Goal.Location, Mage.Get());
                    Test->AddInfo(FString::Printf(TEXT("Approach path valid=%d partial=%d projectedCap=%s points=%d startOffset=%.1f"),
                        IsValid(Path) && Path->IsValid(), IsValid(Path) && Path->IsPartial(), *Goal.Location.ToString(),
                        IsValid(Path) ? Path->PathPoints.Num() : 0,
                        IsValid(Path) && !Path->PathPoints.IsEmpty() ? FVector::Dist2D(Mage->GetActorLocation(), Path->PathPoints[0]) : -1.f));
                }
            }
            if (Mage->bRemovingBarrier)
            {
                bSawBarrierRemoval = true;
                Test->TestFalse(TEXT("No cast overlaps barrier removal"), Mage->bCastingBarrier);
                if (auto* Anim = Mage->GetMesh()->GetAnimInstance())
                    if (auto* Montage = Mage->PlayingBarrierRemovalMontage.Get())
                    {
                        const float Position = Anim->Montage_GetPosition(Montage);
                        bSawReverseProgress |= PreviousRemovalPosition > Position + 0.001f;
                        PreviousRemovalPosition = Position;
                    }
            }
            else PreviousRemovalPosition = -1.f;
            if (Mage->HasActiveBarrier() && !Mage->bCastingBarrier)
                for (const auto& Weak : Mage->JoinedEscort)
                    if (Weak.IsValid() && Weak->IsAlive())
                        MaxGap = FMath::Max(MaxGap, FVector::Dist2D(Mage->GetActorLocation(), Weak->GetActorLocation()));
            if (Now - LastSample >= 0.2f)
            {
                const bool bCruising = Mage->IsEscortMarching() && !Mage->bCastingBarrier &&
                    !Mage->bApproachingMeeting && !Mage->bRecruitBarrierRefreshCasting &&
                    !Mage->bFinishingEscortMarch && !Original->IsWaitingForMage() && Now - Start > 4.f;
                if (bCruising && FVector::Dist2D(LastPosition, Original->GetActorLocation()) < 0.2f)
                    CurrentStop += Now - LastSample;
                else CurrentStop = 0.f;
                LongestStop = FMath::Max(LongestStop, CurrentStop);
                LastPosition = Original->GetActorLocation();
                LastSample = Now;
            }
        }
        if (Now - Start < 90.f && !bMageAttacked) return false;
        Test->TestTrue(TEXT("Level_1 mage spawned"), Mage.IsValid());
        Test->TestTrue(TEXT("Level_1 paired swordsman spawned"), Original.IsValid());
        if (Mage.IsValid() && Original.IsValid())
        {
            const float Travel = FVector::Dist2D(OriginalStart, Original->GetActorLocation());
            Test->AddInfo(FString::Printf(TEXT("Level_1 travel=%.1f maxDomeGap=%.1f longestCruiseStop=%.2f mageAttacked=%d mage=%s sword=%s"),
                Travel, MaxGap, LongestStop, bMageAttacked, *Mage->GetActorLocation().ToString(), *Original->GetActorLocation().ToString()));
            FVector Surface;
            auto* Building = Cast<ARICBuilding>(Mage->Capitol.Get());
            EnemyCombatNavigation::GetSurfacePoint(Original->GetActorLocation(), Building, Surface);
            Test->AddInfo(FString::Printf(TEXT("Final reach distance=%.3f range=%.1f canAttack=%d waiting=%d wall=%d capitol=%d march=%d casting=%d removing=%d recruitCast=%d surface=%s"),
                EnemyCombatNavigation::SurfaceDistance(Original->GetActorLocation(), Building), Original->AttackRange,
                EnemyCombatNavigation::CanAttack(Original.Get(), Building, Original->AttackRange), Original->IsWaitingForMage(),
                Original->IsAttackingWall(), Original->IsAttackingCapitol(), Mage->bEscortMarchActive,
                Mage->bCastingBarrier, Mage->bRemovingBarrier, Mage->bRecruitBarrierRefreshCasting, *Surface.ToString()));
            FCollisionObjectQueryParams Objects;
            Objects.AddObjectTypesToQuery(ECC_WorldStatic); Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
            FCollisionQueryParams Query(SCENE_QUERY_STAT(EscortTestReach), false, Original.Get());
            FHitResult Hit;
            World->LineTraceSingleByObjectType(Hit, Original->GetActorLocation(),
                Surface + (Surface - Original->GetActorLocation()).GetSafeNormal() * 2.f, Objects, Query);
            Test->AddInfo(FString::Printf(TEXT("Final melee ray hits %s; goal=%s"), *GetNameSafe(Hit.GetActor()),
                *Mage->MarchDestinations.FindRef(Original.Get()).ToString()));
            Test->TestFalse(TEXT("Level_1 preserves original companion"), bLostOriginal);
            Test->TestTrue(TEXT("Level_1 pair travels together"), Travel > 400.f);
            Test->TestTrue(TEXT("Level_1 all joined companions remain inside 180 cm dome"), MaxGap <= 180.f);
            Test->TestTrue(TEXT("Level_1 no repeated cruise freeze"), LongestStop < 1.f);
            Test->TestTrue(TEXT("Level_1 mage joins Capitol attack"), bMageAttacked);
            Test->TestTrue(TEXT("Real Blueprint plays barrier removal animation"), bSawBarrierRemoval);
            if (!Mage->BarrierRemovalMontage)
                Test->TestTrue(TEXT("Fallback barrier montage actually runs backwards"), bSawReverseProgress);
        }
        return true;
    }
private:
    void CheckCapitolFloodlight(UWorld* World)
    {
        ASearchlightZone* Site = nullptr;
        for (TActorIterator<ASearchlightZone> It(World); It; ++It)
            if (It->Number == 1 && IsValid(It->Light)) { Site = *It; break; }
        if (!Test->TestNotNull(TEXT("Level_1 has the Capitol searchlight"), Site)) return;
        auto* Light = Site->Light.Get();
        Test->TestTrue(TEXT("Capitol floodlight uses the coverage ring on Level_1"), Light->UsesCapitolCoverageRing());
        const FVector Origin = Light->GetBeamOrigin();
        double GroundZ = Site->GetActorLocation().Z;
        double OuterRingRadius = 0.0;
        for (TActorIterator<ARICBuildZone> It(World); It; ++It)
        {
            if (It->ZoneShape != ERICBuildZoneShape::RingSector) continue;
            const FVector Scale = It->GetActorScale3D().GetAbs();
            const double PlotRadius = It->OuterRadius * FMath::Max(Scale.X, Scale.Y);
            if (PlotRadius > OuterRingRadius && FVector::Dist2D(It->GetActorLocation(), Origin) <= PlotRadius * 0.05)
            {
                OuterRingRadius = PlotRadius;
                GroundZ = It->GetActorLocation().Z;
            }
        }
        Test->TestTrue(TEXT("Level_1 defines an outer build ring around the Capitol"), OuterRingRadius > 0.0);
        Test->TestEqual(TEXT("Capitol outline uses the outer build ring radius"), Site->FixedOutlineRadius, OuterRingRadius);
        const double Radius = Light->GetGroundCoverageRadius(GroundZ);
        Test->TestTrue(TEXT("Capitol floodlight ends at the outer build ring"), FMath::IsNearlyEqual(Radius, OuterRingRadius, 1.0));
        const FRotator StartingRotation = Light->SpotLight->GetComponentRotation();
        Test->TestTrue(TEXT("Capitol uses a narrow downward beam"), StartingRotation.Pitch < 0.0 &&
            StartingRotation.Pitch > -60.0 && Light->SpotLight->OuterConeAngle < 25.0);
        for (TActorIterator<ARICBuilding> It(World); It; ++It)
            if (It->BuildingType == ERICBuildingType::Capitol)
            {
                const double Roof = It->BuildingMesh->Bounds.GetBox().Max.Z;
                Test->TestTrue(TEXT("Light originates just above the Capitol roof"), Origin.Z >= Roof && Origin.Z - Roof < 25.0);
                break;
            }
        Test->AddInfo(FString::Printf(TEXT("Capitol light: roof source %s, ground circle radius %.1f cm"),
            *Origin.ToString(), Radius));

        auto* Cycle = Light->DayNightManager.Get();
        if (!Test->TestNotNull(TEXT("Capitol floodlight has a day/night controller"), Cycle)) return;
        const bool bPreviousNight = Cycle->bIsNight;
        Cycle->bIsNight = true;
        Light->SetActivationRequested(true);
        auto* BeamVisual = Light->FindComponentByClass<UProceduralMeshComponent>();
        if (Test->TestNotNull(TEXT("Capitol has a visible light shaft"), BeamVisual))
        {
            const auto* Section = BeamVisual->GetProcMeshSection(0);
            Test->TestTrue(TEXT("Light shaft is attached at the upper tower lamp"),
                BeamVisual->IsVisible() && BeamVisual->GetAttachParent() == Light->SpotLight &&
                BeamVisual->GetComponentLocation().Equals(Origin) && BeamVisual->GetMaterial(0));
            Test->TestTrue(TEXT("The shaft starts at the lamp with visible opacity"),
                Section && Section->ProcVertexBuffer.IsValidIndex(2) &&
                Section->ProcVertexBuffer[2].Position.IsNearlyZero() && Section->ProcVertexBuffer[2].Color.A >= 190);
            if (Section && Section->ProcVertexBuffer.IsValidIndex(2))
            {
                const FLinearColor LightTint = Light->SpotLight->GetLightColor();
                const FColor ShaftTint = Section->ProcVertexBuffer[2].Color;
                const FColor ExpectedTint = LightTint.ToFColor(false);
                Test->TestTrue(TEXT("Light and visible shaft share the same warm tint"),
                    LightTint.R > LightTint.G && LightTint.G > LightTint.B &&
                    ShaftTint.R == ExpectedTint.R && ShaftTint.G == ExpectedTint.G && ShaftTint.B == ExpectedTint.B);
            }
        }
        Site->SetHighlight(true, false);
        const auto* Pad = Cast<UStaticMeshComponent>(Site->GetDefaultSubobjectByName(TEXT("Pad")));
        Test->TestTrue(TEXT("Selected Capitol searchlight has no filled ground circle at night"),
            Pad && !Pad->IsVisible());
        Site->SetHighlight(false, false);
        auto* Ring = Site->FindComponentByClass<UProceduralMeshComponent>();
        Test->TestTrue(TEXT("The coverage outline is hidden before aiming"),
            Ring && !Ring->IsVisible() && Ring->GetNumSections() > 0);
        if (const auto* Section = Ring ? Ring->GetProcMeshSection(0) : nullptr;
            Section && Section->ProcVertexBuffer.IsValidIndex(1))
        {
            const FVector Midpoint = Ring->GetComponentTransform().TransformPosition(Section->ProcVertexBuffer[1].Position);
            Test->TestTrue(TEXT("Ring follows the actual lighting boundary"),
                FMath::IsNearlyEqual(FVector::Dist2D(Midpoint, Origin), OuterRingRadius, 1.0));
        }

        auto* Probe = World->SpawnActor<AActor>();
        auto* Volume = NewObject<UBoxComponent>(Probe);
        Probe->SetRootComponent(Volume);
        Volume->SetBoxExtent(FVector(1.0));
        Volume->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Volume->ComponentTags.Add(TEXT("SearchlightVolume"));
        Volume->RegisterComponent();
        const FVector GroundCenter(Origin.X, Origin.Y, GroundZ);
        const FVector Forward = Light->SpotLight->GetForwardVector().GetSafeNormal2D();
        const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward);
        Probe->SetActorLocation(GroundCenter + Forward * (Radius * 0.22));
        Test->TestTrue(TEXT("The beam illuminates the ground nearer the Capitol"), Light->IsActorIlluminated(Probe));
        Probe->SetActorLocation(GroundCenter + Forward * (Radius * 0.95));
        Test->TestTrue(TEXT("The directed beam reaches the outer ring in front of it"), Light->IsActorIlluminated(Probe));
        Probe->SetActorLocation(GroundCenter + Side * (Radius * 0.75));
        Test->TestFalse(TEXT("The beam does not light the adjacent quarter of the ring"), Light->IsActorIlluminated(Probe));
        Probe->SetActorLocation(GroundCenter + Forward * (Radius * 1.05));
        Test->TestFalse(TEXT("Light stops outside the ring"), Light->IsActorIlluminated(Probe));
        const bool bFollowMouse = Light->bFollowMouseCursor;
        Light->bFollowMouseCursor = false;
        Light->SetPlayerControl(false);
        Light->SetAimLocation(GroundCenter + Side * (Radius * 0.8));
        Light->Tick(0.25f);
        Test->TestTrue(TEXT("An unselected Capitol floodlight retains its aim"),
            Light->SpotLight->GetComponentRotation().Equals(StartingRotation));
        Light->SetPlayerControl(true);
        Light->SetAimLocation(GroundCenter + Side * (Radius * 0.8));
        Light->Tick(2.f);
        Test->TestTrue(TEXT("Selecting and aiming the Capitol floodlight turns its beam"),
            FVector::DotProduct(Light->SpotLight->GetForwardVector().GetSafeNormal2D(), Side) > 0.99);
        Test->TestTrue(TEXT("The coverage outline is visible while the light turns"), Ring && Ring->IsVisible());
        Light->SetAimLocation(Origin + Side * 500.0 + FVector::UpVector * 1000.0);
        Light->Tick(2.f);
        Test->TestTrue(TEXT("Turning the Capitol light preserves its downward pitch"),
            FMath::IsNearlyEqual(Light->SpotLight->GetComponentRotation().Pitch, StartingRotation.Pitch, 0.01));
        Test->TestTrue(TEXT("The coverage outline stays visible while aim is held"), Ring && Ring->IsVisible());
        if (BeamVisual)
            Test->TestTrue(TEXT("Visible light shaft follows the spotlight as it rotates"),
                BeamVisual->GetForwardVector().Equals(Light->SpotLight->GetForwardVector()));
        Probe->SetActorLocation(GroundCenter + Side * (Radius * 0.95));
        Test->TestTrue(TEXT("The turned beam reaches the newly selected sector"), Light->IsActorIlluminated(Probe));
        Probe->SetActorLocation(GroundCenter + Side * (Radius * 1.05));
        Test->TestFalse(TEXT("Aimed beam still stops at the outer ring"), Light->IsActorIlluminated(Probe));
        Light->SetPlayerControl(true);
        Light->bFollowMouseCursor = bFollowMouse;
        Light->SpotLight->SetWorldRotation(StartingRotation);
        Probe->Destroy();
        Cycle->bIsNight = bPreviousNight;
        Light->SetActivationRequested(true);
        Site->SetHighlight(true, false);
    }

    FAutomationTestBase* Test;
    TWeakObjectPtr<AEnemyMageAI> Mage;
    TWeakObjectPtr<AEnemySwordsmanAI> Original;
    FVector OriginalStart, LastPosition;
    float Start = -1.f, LastSample = 0.f, CurrentStop = 0.f, LongestStop = 0.f, MaxGap = 0.f;
    bool bLostOriginal = false, bMageAttacked = false;
    bool bSawBarrierRemoval = false, bSawReverseProgress = false;
    bool bLoggedApproach = false;
    float PreviousRemovalPosition = -1.f;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyLevelOneTest, "RaidIsComing.AI.LevelOneEscort",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEnemyLevelOneTest::RunTest(const FString& Parameters)
{
    // Executed in a separate unattended editor. The map is loaded and played,
    // never saved; its spawner, balance, navmesh and montage defaults are real.
    UWorld* EditorWorld = GEditor->GetEditorWorldContext().World();
    if (!EditorWorld || EditorWorld->GetOutermost()->GetName() != TEXT("/Game/Levels/Level_1"))
        FAutomationEditorCommonUtils::LoadMap(TEXT("/Game/Levels/Level_1"));
    EditorWorld = GEditor->GetEditorWorldContext().World();
    // Headless fixed-time tests can reach PIE before the editor's asynchronous
    // initial navmesh build has finished. Duplicate completed navigation data.
    if (auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(EditorWorld))
    {
        Nav->Build();
        for (ANavigationData* Data : Nav->NavDataSet) if (Data) Data->EnsureBuildCompletion();
    }
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    ADD_LATENT_AUTOMATION_COMMAND(FObserveLevelOneCommand(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
