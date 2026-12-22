#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Tests/AutomationEditorCommon.h"
#include "Construction/RICConstructionComponent.h"
#include "Construction/RICBuilding.h"
#include "Construction/RICBuildZone.h"
#include "Construction/RICMoneyComponent.h"
#include "Construction/RICPassage.h"
#include "Construction/RICPlacementMath.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRICBuildMenuPlacementTest,
    "RaidIsComing.Construction.BuildMenu.SavedPosition",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRICBuildMenuPlacementTest::RunTest(const FString& Parameters)
{
    UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
    if (!TestNotNull(TEXT("Test world"), World)) return false;
    APlayerController* Controller = World->SpawnActor<APlayerController>();
    if (!TestNotNull(TEXT("Controller"), Controller)) return false;
    Controller->SetAsLocalPlayerController();
    URICMoneyComponent* Money = NewObject<URICMoneyComponent>(Controller);
    Controller->AddInstanceComponent(Money);
    Money->RegisterComponent();
    Money->CurrentMoney = 1000;
    URICConstructionComponent* Construction = NewObject<URICConstructionComponent>(Controller);
    Controller->AddInstanceComponent(Construction);
    Construction->RegisterComponent();
    ARICBuildZone* Zone = World->SpawnActor<ARICBuildZone>();
    Zone->HalfSize = FVector2D(500.0, 500.0);

    UClass* TowerClass = LoadClass<ARICBuilding>(nullptr,
        TEXT("/Game/Blueprints/Buildings/BP_ArcherTower.BP_ArcherTower_C"));
    if (!TestNotNull(TEXT("Existing archer Blueprint"), TowerClass)) return false;
    ARICBuilding* Defaults = TowerClass->GetDefaultObject<ARICBuilding>();
    if (!TestNotNull(TEXT("Configured tower mesh"), Defaults->BuildingMesh->GetStaticMesh().Get())) return false;
    const int32 PreviousCost = Defaults->ConstructionCost;
    ON_SCOPE_EXIT
    {
        Construction->CancelPreview();
        Defaults->ConstructionCost = PreviousCost;
    };
    Defaults->ConstructionCost = 73;
    TestEqual(TEXT("Archer uses the shared price printed on the menu"), Defaults->GetConstructionCost(), 150);
    Zone->HalfSize = FVector2D(10000.0, 10000.0);
    ARICBuildZone* OtherZone = World->SpawnActor<ARICBuildZone>(
        FVector(50000.0, 0.0, 0.0), FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Other build zone"), OtherZone)) return false;
    OtherZone->HalfSize = Zone->HalfSize;
    Construction->SetPreviewHighlightTarget(Zone);

    FVector Ground(125.0, -80.0, 0.0);
    auto BeginFrozenSelection = [&]()
    {
        // Позиция для запуска теста без мыши.
        TGuardValue<TOptional<FVector>> PositionGuard(Construction->FixedGroundPosition, TOptional<FVector>(Ground));
        if (!Construction->StartPreview(TowerClass)) return false;
        TestTrue(TEXT("Translucent placement preview uses the fallback mesh"),
            Construction->PreviewActor->GetStaticMeshComponent()->IsDisallowNanite());
        FVector Saved;
        if (!Construction->FreezePreview(Saved)) return false;
        TestTrue(TEXT("Ground anchor preserved"), Saved.Equals(Ground, 0.01));
        TestTrue(TEXT("Preview hidden"), Construction->PreviewActor->IsHidden());
        TestFalse(TEXT("Frozen preview does not tick"), Construction->IsComponentTickEnabled());
        return true;
    };
    if (!TestTrue(TEXT("Open selection"), BeginFrozenSelection())) return false;
    TestTrue(TEXT("Available tower can be offered in the menu"), Construction->CanPlaceAt(TowerClass, Ground));
    TestTrue(TEXT("Clicked zone highlighted"), Zone->HighlightMesh->IsVisible());
    TestFalse(TEXT("Other zone stays hidden"), OtherZone->HighlightMesh->IsVisible());
    Construction->TickComponent(0.016f, LEVELTICK_All, nullptr);
    TestTrue(TEXT("Tick cannot reveal frozen preview"), Construction->PreviewActor->IsHidden());
    TestTrue(TEXT("Place via existing pipeline"), Construction->TryPlaceAt(TowerClass, Ground));
    TestEqual(TEXT("Exactly one payment"), Money->CurrentMoney, 850);
    int32 Count = 0;
    for (TActorIterator<ARICBuilding> It(World); It; ++It)
    {
        ++Count;
        const FVector Center = It->BuildingMesh->Bounds.Origin;
        TestTrue(TEXT("Footprint at saved XY, not cursor"), FVector2D(Center).Equals(FVector2D(Ground), 0.01));
    }
    TestEqual(TEXT("Exactly one building"), Count, 1);
    TestFalse(TEXT("Duplicate selection rejected"), Construction->TryPlaceAt(TowerClass, Ground));
    TestEqual(TEXT("Duplicate does not charge"), Money->CurrentMoney, 850);

    TestTrue(TEXT("Select occupied position"), BeginFrozenSelection());
    TestFalse(TEXT("Occupied position cannot offer a tower"), Construction->CanPlaceAt(TowerClass, Ground));
    TestFalse(TEXT("Existing overlap check rejects"), Construction->TryPlaceAt(TowerClass, Ground));
    TestEqual(TEXT("Overlap does not charge"), Money->CurrentMoney, 850);
    for (TActorIterator<ARICBuilding> It(World); It; ++It) It->Destroy();

    Money->CurrentMoney = 0;
    TestTrue(TEXT("Select without money"), BeginFrozenSelection());
    TestFalse(TEXT("Unaffordable tower cannot be offered"), Construction->CanPlaceAt(TowerClass, Ground));
    TestFalse(TEXT("Existing economy rejects"), Construction->TryPlaceAt(TowerClass, Ground));
    TestEqual(TEXT("Balance unchanged"), Money->CurrentMoney, 0);

    Money->CurrentMoney = 1000;
    TestTrue(TEXT("Select before zone changes"), BeginFrozenSelection());
    Zone->bAllowArcherTowers = false;
    TestFalse(TEXT("Disallowed tower cannot be offered"), Construction->CanPlaceAt(TowerClass, Ground));
    TestFalse(TEXT("Zone revalidated after opening menu"), Construction->TryPlaceAt(TowerClass, Ground));
    TestEqual(TEXT("Invalid zone does not charge"), Money->CurrentMoney, 1000);
    Zone->bAllowArcherTowers = true;
    TestTrue(TEXT("Select before available area shrinks"), BeginFrozenSelection());
    Zone->HalfSize = FVector2D(130.0, 130.0);
    TestFalse(TEXT("Tower outside zone cannot be offered"), Construction->CanPlaceAt(TowerClass, Ground));
    TestFalse(TEXT("Saved anchor cannot snap to fit a smaller area"), Construction->TryPlaceAt(TowerClass, Ground));
    TestEqual(TEXT("Out-of-bounds does not charge"), Money->CurrentMoney, 1000);
    Zone->HalfSize = FVector2D(10000.0, 10000.0);
    TestTrue(TEXT("Select then cancel"), BeginFrozenSelection());
    Construction->CancelPreview();
    TestFalse(TEXT("Cancel deletes preview"), Construction->IsBuildingMode());
    TestFalse(TEXT("Cancel hides the clicked zone"), Zone->HighlightMesh->IsVisible());
    TestEqual(TEXT("Cancel does not charge"), Money->CurrentMoney, 1000);

    TestTrue(TEXT("Select before trying a different build zone"), BeginFrozenSelection());
    TestFalse(TEXT("Placement outside the clicked zone rejected"),
        Construction->TryPlaceAt(TowerClass, OtherZone->GetActorLocation()));
    TestEqual(TEXT("Placement in the other zone does not charge"), Money->CurrentMoney, 1000);

    UClass* MageClass = LoadClass<ARICBuilding>(nullptr,
        TEXT("/Game/Blueprints/Buildings/BP_MageTower.BP_MageTower_C"));
    if (!TestNotNull(TEXT("Existing mage Blueprint"), MageClass)) return false;
    constexpr int32 MageCost = 200;
    TestEqual(TEXT("Mage uses the shared price printed on the menu"), MageClass->GetDefaultObject<ARICBuilding>()->GetConstructionCost(),
        MageCost);
    Money->CurrentMoney = MageCost - 1;
    if (!TestTrue(TEXT("Freeze selection before checking tower price"), BeginFrozenSelection())) return false;
    TestTrue(TEXT("Archer remains available"), Construction->CanPlaceAt(TowerClass, Ground));
    TestFalse(TEXT("Mage is unavailable at the same position"), Construction->CanPlaceAt(MageClass, Ground));
    TestFalse(TEXT("Affordability uses the shared price"), Construction->TryPlaceAt(MageClass, Ground));
    TestEqual(TEXT("Rejected placement does not charge"), Money->CurrentMoney, MageCost - 1);
    Money->CurrentMoney = FMath::Max(1000, MageCost);
    const int32 BeforeMage = Money->CurrentMoney;
    TestTrue(TEXT("Freeze archer before selecting mage"), BeginFrozenSelection());
    TestTrue(TEXT("Build mage from frozen archer selection"), Construction->TryPlaceAt(MageClass, Ground));
    TestEqual(TEXT("Mage uses its actual price"), Money->CurrentMoney, BeforeMage - MageCost);
    int32 MageCount = 0;
    for (TActorIterator<ARICBuilding> It(World); It; ++It)
    {
        if (!It->IsActorBeingDestroyed() && It->IsA(MageClass))
        {
            ++MageCount;
            TestTrue(TEXT("Mage footprint keeps saved XY"), FVector2D(It->BuildingMesh->Bounds.Origin).Equals(FVector2D(Ground), 0.01));
        }
    }
    TestEqual(TEXT("Exactly one mage"), MageCount, 1);

    for (TActorIterator<ARICBuilding> It(World); It; ++It) It->Destroy();
    // Смена меша с другим pivot у границы кольцевой зоны.
    Zone->ZoneShape = ERICBuildZoneShape::RingSector;
    Zone->InnerRadius = 440.0f;
    Zone->OuterRadius = 600.0f;
    Zone->StartAngleDegrees = 0.0f;
    Zone->ArcAngleDegrees = 90.0f;
    Zone->SetActorLocation(FVector(0.0, 0.0, 15.0));
    RICPlacement::FRegion Region;
    Region.bRing = true;
    Region.BuildingHalf = Construction->FootprintHalfSize;
    Region.Inner = Zone->InnerRadius;
    Region.Outer = Zone->OuterRadius;
    Region.StartDegrees = Zone->StartAngleDegrees;
    Region.ArcDegrees = Zone->ArcAngleDegrees;
    FVector2D RingCenter;
    if (!TestTrue(TEXT("Find existing ring boundary position"),
        RICPlacement::FindNearest(Region, FVector2D(900.0, 900.0), RingCenter))) return false;
    Ground = FVector(RingCenter.X, RingCenter.Y, 15.0);
    Money->CurrentMoney = FMath::Max(1000, MageCost);
    const int32 BeforeRingMage = Money->CurrentMoney;
    TestTrue(TEXT("Freeze archer at ring boundary"), BeginFrozenSelection());
    const FVector ArcherCenter = Construction->PreviewActor->GetStaticMeshComponent()->Bounds.Origin;
    TestTrue(TEXT("Saved point is actual footprint center"), FVector2D(ArcherCenter).Equals(FVector2D(Ground), 0.01));
    TestTrue(TEXT("Mage fits same footprint despite different pivot"), Construction->TryPlaceAt(MageClass, Ground));
    TestEqual(TEXT("Ring mage charged once"), Money->CurrentMoney, BeforeRingMage - MageCost);

    for (TActorIterator<ARICBuilding> It(World); It; ++It) It->Destroy();
    Zone->ZoneShape = ERICBuildZoneShape::Rectangle;
    Zone->HalfSize = FVector2D(90.0, 90.0);
    Zone->SetActorLocation(FVector::ZeroVector);
    Ground = FVector::ZeroVector;
    const FVector MageWantedAtEdge(85.0, 0.0, 0.0);
    Money->CurrentMoney = MageCost;
    TestTrue(TEXT("Freeze a tower preview inside a narrow build area"), BeginFrozenSelection());
    TestTrue(TEXT("Mage stays available when it can fit after snapping inward"),
        Construction->CanPlaceAt(MageClass, MageWantedAtEdge));
    TestTrue(TEXT("Mage placement snaps to the available width"),
        Construction->TryPlaceAt(MageClass, MageWantedAtEdge));
    TestEqual(TEXT("Snapped mage is charged once"), Money->CurrentMoney, 0);
    int32 NarrowMageCount = 0;
    for (TActorIterator<ARICBuilding> It(World); It; ++It)
    {
        if (It->IsA(MageClass) && !It->IsActorBeingDestroyed())
        {
            ++NarrowMageCount;
            TestTrue(TEXT("Snapped mage remains inside the narrow build area"),
                FMath::Abs(It->BuildingMesh->Bounds.Origin.X) < Zone->HalfSize.X
                && FMath::Abs(It->BuildingMesh->Bounds.Origin.Y) < Zone->HalfSize.Y);
        }
    }
    TestEqual(TEXT("Exactly one snapped mage"), NarrowMageCount, 1);

    UClass* BarrierClass = LoadClass<ARICBuilding>(nullptr,
        TEXT("/Game/Blueprints/Buildings/BP_Barrier.BP_Barrier_C"));
    if (!TestNotNull(TEXT("Existing barrier Blueprint"), BarrierClass)) return false;
    TestNotNull(TEXT("Imported wall menu texture"),
        LoadObject<UTexture2D>(nullptr, TEXT("/Game/Assets/UI/Wall.Wall")));
    ARICBuilding* BarrierDefaults = BarrierClass->GetDefaultObject<ARICBuilding>();
    const int32 PreviousBarrierCost = BarrierDefaults->ConstructionCost;
    ON_SCOPE_EXIT { BarrierDefaults->ConstructionCost = PreviousBarrierCost; };
    BarrierDefaults->ConstructionCost = 73;
    TestEqual(TEXT("Barrier uses the shared price printed on the menu"), BarrierDefaults->GetConstructionCost(), 50);
    const UStaticMeshComponent* BarrierMesh = BarrierClass->GetDefaultObject<ARICBuilding>()->BuildingMesh.Get();
    if (!TestNotNull(TEXT("Configured fence mesh"), BarrierMesh)) return false;
    const FVector BarrierScale = BarrierMesh->GetRelativeScale3D();
    const FBoxSphereBounds BarrierBounds = BarrierMesh->CalcBounds(FTransform(
        BarrierMesh->GetRelativeRotation().Quaternion(), BarrierMesh->GetRelativeLocation(), BarrierScale));
    UStaticMesh* PassagePlane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
    if (!TestNotNull(TEXT("Passage highlight plane"), PassagePlane)) return false;
    struct FPassageCase { FVector2D HalfSize; float Yaw; int32 Level; };
    const FPassageCase PassageCases[] = {
        { FVector2D(140.0, 30.0), 30.0f, 1 },
        { FVector2D(115.0, 65.0), 0.0f, 2 },
        { FVector2D(115.0, 95.0), 61.0f, 2 },
        { FVector2D(115.0, 65.0), 120.0f, 3 },
        { FVector2D(55.0, 10.0), 120.0f, 3 }
    };
    int32 PassageIndex = 0;
    for (const FPassageCase& PassageCase : PassageCases)
    {
        const FVector PassageLocation(10000.0 + PassageIndex * 1000.0, 0.0, 0.0);
        ARICPassage* Passage = World->SpawnActor<ARICPassage>(
            PassageLocation, FRotator(0.0, PassageCase.Yaw, 0.0));
        if (!TestNotNull(TEXT("Passage fit test actor"), Passage)) return false;
        Passage->HalfSize = FVector(PassageCase.HalfSize.X, PassageCase.HalfSize.Y, 100.0);
        Passage->HighlightMesh->SetStaticMesh(PassagePlane);
        Passage->OnConstruction(Passage->GetActorTransform());
        const FVector HighlightExtent = PassagePlane->GetBounds().BoxExtent * Passage->HighlightMesh->GetRelativeScale3D();
        TestTrue(TEXT("Fallback highlight fits the authored passage width"),
            FMath::IsNearlyEqual(HighlightExtent.X, PassageCase.HalfSize.X));
        TestTrue(TEXT("Fallback highlight fits the authored passage depth"),
            FMath::IsNearlyEqual(HighlightExtent.Y, PassageCase.HalfSize.Y));
        FTransform FenceTransform;
        const FString Description = FString::Printf(
            TEXT("Fence fits Level %d passage %d at %.0f x %.0f"), PassageCase.Level, PassageIndex,
            PassageCase.HalfSize.X, PassageCase.HalfSize.Y);
        if (TestTrue(Description, Construction->GetBarrierTransform(
            *Passage, *BarrierMesh, BarrierScale, BarrierBounds, FenceTransform)))
        {
            const FBoxSphereBounds FittedBounds = BarrierMesh->CalcBounds(FTransform(
                BarrierMesh->GetRelativeRotation().Quaternion(), FVector::ZeroVector,
                FenceTransform.GetScale3D()));
            TestTrue(TEXT("Fence footprint stays inside the passage"),
                FittedBounds.BoxExtent.X <= Passage->HalfSize.X &&
                FittedBounds.BoxExtent.Y <= Passage->HalfSize.Y);
            TestEqual(TEXT("Fence height is preserved"), FittedBounds.BoxExtent.Z, BarrierBounds.BoxExtent.Z);
            TestFalse(TEXT("Buying a barrier requires no world preview"), Construction->IsBuildingMode());
            Money->CurrentMoney = 49;
            TestFalse(TEXT("Cannot buy a barrier for 49 gold"), Construction->TryPlaceBarrierAtPassage(Passage, BarrierClass));
            TestEqual(TEXT("Rejected purchase keeps the gold"), Money->CurrentMoney, 49);
            TestTrue(TEXT("Rejected purchase leaves the passage open"), Passage->IsOpen());
            Money->CurrentMoney = 50;
            TestTrue(TEXT("Can buy a barrier for 50 gold"), Construction->TryPlaceBarrierAtPassage(Passage, BarrierClass));
            TestEqual(TEXT("Successful purchase charges exactly 50 gold"), Money->CurrentMoney, 0);
            TestFalse(TEXT("Successful purchase closes the selected passage"), Passage->IsOpen());
            Money->CurrentMoney = 50;
            TestFalse(TEXT("Occupied passage rejects a second purchase"), Construction->TryPlaceBarrierAtPassage(Passage, BarrierClass));
            TestEqual(TEXT("Rejected repeat purchase keeps the gold"), Money->CurrentMoney, 50);
        }
        ++PassageIndex;
    }
    return true;
}
#endif
