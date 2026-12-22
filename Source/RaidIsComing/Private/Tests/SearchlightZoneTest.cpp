#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Lighting/Searchlight.h"
#include "Lighting/SearchlightCameraOffset.h"
#include "Lighting/SearchlightZone.h"
#include "Lighting/DayNightManager.h"
#include "Construction/RICMoneyComponent.h"
#include "EngineUtils.h"
#include "Editor.h"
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
    const auto* Model = Site->Light->TowerMesh.Get();
    const UStaticMesh* TowerMesh = Model ? Model->GetStaticMesh() : nullptr;
    if (TestNotNull(TEXT("Searchlight tower mesh"), TowerMesh))
    {
        TestEqual(TEXT("Searchlight uses Spotlight"), TowerMesh->GetFName(), FName(TEXT("Spotlight")));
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
    TestTrue(TEXT("Tower light shaft starts above the model"),
        Model && Beam && Beam->IsVisible() && Beam->GetComponentLocation().Equals(Light->GetBeamOrigin()) &&
        Light->GetBeamOrigin().Z > Model->Bounds.GetBox().Max.Z);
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
    View.Location = FVector(110, 220, 1500);
    View.Rotation = FRotator(-60, 110, 0);
    Camera->ModifyCamera(.016f, View);
    TestTrue(TEXT("Focus remains centered after orbiting"), (View.Location + View.Rotation.Vector() *
        (-View.Location.Z / View.Rotation.Vector().Z)).Equals(Target, .01));

    Camera->CenterOn(FVector(1200, 900, 0));
    Camera->ClearOffset();
    const FVector CapitolCameraLocation(100, 200, 1500);
    View.Location = CapitolCameraLocation;
    Camera->ModifyCamera(.016f, View);
    TestTrue(TEXT("Selecting the central light restores the camera rig and cancels pending pan"),
        View.Location.Equals(CapitolCameraLocation));

    for (const TCHAR* Map : {TEXT("/Game/Levels/Level_2"), TEXT("/Game/Levels/Level_3")})
    {
        FAutomationEditorCommonUtils::LoadMap(Map);
        UWorld* Level = GEditor->GetEditorWorldContext().World();
        if (!TestNotNull(FString::Printf(TEXT("%s loads"), Map), Level)) continue;
        if (!TestEqual(TEXT("Loaded requested map"), Level->GetOutermost()->GetName(), FString(Map))) continue;
        auto* LevelNight = Level->SpawnActor<ADayNightManager>();
        LevelNight->LightingMode = ERICLightingMode::PermanentNight;
        int32 BuiltSites = 0;
        for (TActorIterator<ASearchlightZone> It(Level); It; ++It)
        {
            if (It->Number < 2) continue;
            auto* Funds = NewObject<URICMoneyComponent>(*It);
            Funds->CurrentMoney = ASearchlightZone::ConstructionCost;
            const FString SiteName = FString::Printf(TEXT("%s site %d"), Map, It->Number);
            if (!TestTrue(SiteName + TEXT(" builds"), It->Build(*Funds))) continue;
            ++BuiltSites;
            auto* BuiltLight = It->Light.Get();
            BuiltLight->DayNightManager = LevelNight;
            if (!BuiltLight->HasActorBegunPlay()) BuiltLight->DispatchBeginPlay();
            const auto* Shaft = BuiltLight->FindComponentByClass<UProceduralMeshComponent>();
            TestTrue(SiteName + TEXT(" beam starts at the lamp"),
                Shaft && Shaft->IsVisible() && Shaft->GetComponentLocation().Equals(BuiltLight->GetBeamOrigin()));
            const auto* Outline = It->FindComponentByClass<UProceduralMeshComponent>();
            TestTrue(SiteName + TEXT(" has a continuous radius mesh"), Outline && Outline->GetNumSections() == 1);
        }
        TestTrue(FString::Printf(TEXT("%s has buildable searchlights"), Map), BuiltSites > 0);
        Level->GetOutermost()->SetDirtyFlag(false);
    }
    return true;
}
#endif
