#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Lighting/Searchlight.h"
#include "Lighting/SearchlightCameraOffset.h"
#include "Lighting/SearchlightZone.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationEditorCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSearchlightZoneTest, "RaidIsComing.Lighting.FixedZones",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSearchlightZoneTest::RunTest(const FString& Parameters)
{
    UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
    auto* Site = World->SpawnActor<ASearchlightZone>(FVector(800, 900, 0), FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Fixed site"), Site)) return false;
    Site->Number = 4;
    if (!TestTrue(TEXT("Build zone four first"), Site->Build())) return false;
    const UStaticMesh* TowerMesh = Site->Light->TowerMesh->GetStaticMesh();
    if (TestNotNull(TEXT("Searchlight tower mesh"), TowerMesh))
    {
        TestEqual(TEXT("Searchlight uses the village watchtower"),
            TowerMesh->GetFName(), FName(TEXT("Spotlight")));
    }
    TestEqual(TEXT("Zone owns number"), Site->Light->ZoneNumber, 4);
    TestFalse(TEXT("Occupied zone"), Site->Build());
    TestFalse(TEXT("Local beam"), Site->Light->bUseCapitolSearchlight);
    TestTrue(TEXT("Placement"), Site->Light->GetActorLocation().Equals(Site->GetActorLocation()));
    auto* Other = World->SpawnActor<ASearchlightZone>();
    if (!TestNotNull(TEXT("Second site"), Other)) return false;
    Other->Number = 4;
    TestFalse(TEXT("Duplicate ID"), Other->Build());
    Other->Number = 1;
    TestFalse(TEXT("Reserved central ID"), Other->Build());

    auto* Camera = NewObject<USearchlightCameraOffset>();
    FMinimalViewInfo View;
    View.Location = FVector(100, 200, 1500);
    View.Rotation = FRotator(-45, 0, 0);
    View.FOV = 72;
    const FVector Target(800, 900, 0);
    Camera->CenterOn(Target);
    Camera->ModifyCamera(.016f, View);
    TestTrue(TEXT("Focus"), (View.Location + View.Rotation.Vector() *
        (-View.Location.Z / View.Rotation.Vector().Z)).Equals(Target, .01));
    TestEqual(TEXT("Height"), View.Location.Z, 1500.);
    TestEqual(TEXT("Zoom"), View.FOV, 72.f);
    TestTrue(TEXT("Pitch and yaw"), View.Rotation.Equals(FRotator(-45, 0, 0)));
    const FVector Previous = View.Location;
    View.Location = FVector(110, 220, 1500);
    Camera->ModifyCamera(.016f, View);
    TestTrue(TEXT("Manual pan still applies"), View.Location.Equals(Previous + FVector(10,20,0)));

    Camera->CenterOn(FVector(1200, 900, 0));
    Camera->ClearOffset();
    const FVector CapitolCameraLocation(100, 200, 1500);
    View.Location = CapitolCameraLocation;
    Camera->ModifyCamera(.016f, View);
    TestTrue(TEXT("Selecting the central light restores the camera rig and cancels pending pan"),
        View.Location.Equals(CapitolCameraLocation));
    return true;
}
#endif
