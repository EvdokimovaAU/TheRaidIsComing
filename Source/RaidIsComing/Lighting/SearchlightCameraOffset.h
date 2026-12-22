#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraTypes.h"
#include "Camera/CameraModifier.h"
#include "SearchlightCameraOffset.generated.h"

// Keep the selected model on the camera's center ray as the rig rotates.
UCLASS()
class RAIDISCOMING_API USearchlightCameraOffset : public UCameraModifier
{
    GENERATED_BODY()
public:
    void SetHomeTarget(FVector Target) { HomeTarget = Target; FocusTarget = Target; }
    void CenterOn(FVector Target) { FocusTarget = Target; }
    void ClearOffset() { FocusTarget = HomeTarget; }

    virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& POV) override
    {
        if (!FocusTarget.IsSet()) return false;
        const FVector Target = FocusTarget.GetValue();
        const FVector Ray = POV.Rotation.Vector();
        if (FMath::Abs(Ray.Z) > KINDA_SMALL_NUMBER)
        {
            const FVector Center = POV.Location + Ray * ((Target.Z - POV.Location.Z) / Ray.Z);
            POV.Location += FVector(Target.X - Center.X, Target.Y - Center.Y, 0);
        }
        return false;
    }
private:
    TOptional<FVector> FocusTarget;
    TOptional<FVector> HomeTarget;
};
