#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "RICSwitchHintWidget.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FRICSwitchHintFinished);

UCLASS()
class RAIDISCOMING_API URICSwitchHintWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    void BuildHint();
    void Dismiss();
    UPROPERTY()
    FRICSwitchHintFinished OnFinished;

protected:
    virtual void NativeTick(const FGeometry& Geometry, float DeltaTime) override;

private:
    float Fade = 0.f;
    bool bDismissing = false;
};
