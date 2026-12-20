#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Lighting/Searchlight.h"
#include "Lighting/SearchlightCameraOffset.h"
#include "Lighting/SearchlightZone.h"
#include "Lighting/DayNightManager.h"
#include "Construction/RICMoneyComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"
#include "Tests/AutomationEditorCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSearchlightZoneTest, "RaidIsComing.Lighting.FixedZones",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSearchlightZoneTest::RunTest(const FString& Parameters)
{
    TestNotNull(TEXT("Projector button texture"), LoadObject<UTexture2D>(nullptr, TEXT("/Game/UI/Projector.Projector")));
    TestEqual(TEXT("Searchlight price matches the icon"), ASearchlightZone::ConstructionCost, 300);
    UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
    auto* Site = World->SpawnActor<ASearchlightZone>(FVector(800, 900, 0), FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Fixed site"), Site)) return false;
    Site->Number = 4;
    Site->BeamRange = 1850.f;
    auto* Money = NewObject<URICMoneyComponent>(Site);
    Money->CurrentMoney = Site->ConstructionCost - 1;
    TestFalse(TEXT("A searchlight cannot be built without enough gold"), Site->Build(*Money));
    TestNull(TEXT("Unaffordable order spawns no searchlight"), Site->Light.Get());
    TestEqual(TEXT("Unaffordable order keeps the gold balance"), Money->CurrentMoney, Site->ConstructionCost - 1);
    Money->AddMoney(1);
    if (!TestTrue(TEXT("Build zone four with exact funds"), Site->Build(*Money))) return false;
    TestEqual(TEXT("Construction spends the displayed price"), Money->CurrentMoney, 0);
    const auto* Panels = Site->Light->FindComponentByClass<UInstancedStaticMeshComponent>();
    TestTrue(TEXT("Tower uses four sides and a roof made from the Fence model"), Panels && Panels->GetInstanceCount() == 5);
    const UStaticMesh* TowerMesh = Panels ? Panels->GetStaticMesh() : nullptr;
    if (TestNotNull(TEXT("Searchlight tower mesh"), TowerMesh))
    {
        TestEqual(TEXT("Searchlight uses the supplied wooden model"), TowerMesh->GetFName(), FName(TEXT("Fence")));
        TestTrue(TEXT("Tower uses the material with its imported wood texture"),
            Panels->GetMaterial(0) && Panels->GetMaterial(0)->GetFName() == FName(TEXT("M_Fence")));
    }
    TestEqual(TEXT("Zone owns number"), Site->Light->ZoneNumber, 4);
    Money->AddMoney(Site->ConstructionCost * 2);
    const int32 BalanceAfterBuild = Money->CurrentMoney;
    TestFalse(TEXT("Occupied zone"), Site->Build(*Money));
    TestFalse(TEXT("Local beam"), Site->Light->bUseCapitolSearchlight);
    TestTrue(TEXT("Placement"), Site->Light->GetActorLocation().Equals(Site->GetActorLocation()));
    auto* Night = World->SpawnActor<ADayNightManager>();
    Night->LightingMode = ERICLightingMode::PermanentNight;
    auto* Light = Site->Light.Get();
    Light->DayNightManager = Night;
    if (!Light->HasActorBegunPlay()) Light->DispatchBeginPlay();
    TestEqual(TEXT("Tower keeps the range from its construction zone"), Light->SpotLight->AttenuationRadius, Site->BeamRange);
    const FLinearColor Tint = Light->SpotLight->GetLightColor();
    TestTrue(TEXT("Tower has the same warm narrow spotlight"), Tint.R > Tint.G && Tint.G > Tint.B &&
        Light->SpotLight->OuterConeAngle < 25.f);
    const auto* Beam = Light->FindComponentByClass<UProceduralMeshComponent>();
    TestTrue(TEXT("Tower light shaft starts above the wooden platform"),
        Panels && Beam && Beam->IsVisible() && Beam->GetComponentLocation().Equals(Light->GetBeamOrigin()) &&
        Light->GetBeamOrigin().Z > Panels->Bounds.GetBox().Max.Z);
    Light->bFollowMouseCursor = false;
    Light->SetPlayerControl(true);
    const float Pitch = Light->SpotLight->GetComponentRotation().Pitch;
    Light->SetAimLocation(Light->GetBeamOrigin() + FVector(0.f, 500.f, 200.f));
    Light->Tick(2.f);
    TestTrue(TEXT("Aiming the wooden tower turns only its azimuth"),
        Light->SpotLight->GetForwardVector().Y > 0.5 &&
        FMath::IsNearlyEqual(Light->SpotLight->GetComponentRotation().Pitch, Pitch, 0.01f));
    auto* Other = World->SpawnActor<ASearchlightZone>();
    if (!TestNotNull(TEXT("Second site"), Other)) return false;
    Other->Number = 4;
    TestFalse(TEXT("Duplicate ID disables the build action"), Other->CanBuild(*Money));
    TestFalse(TEXT("Duplicate ID"), Other->Build(*Money));
    Other->Number = 1;
    TestFalse(TEXT("Reserved central ID"), Other->Build(*Money));
    Other->Number = 3;
    Other->LightClass = nullptr;
    TestFalse(TEXT("Missing searchlight class"), Other->Build(*Money));
    TestEqual(TEXT("Rejected orders never spend gold"), Money->CurrentMoney, BalanceAfterBuild);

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
