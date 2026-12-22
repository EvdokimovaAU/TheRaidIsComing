#pragma once

#include "Blueprint/UserWidget.h"
#include "RICSettingsWidgets.generated.h"

UCLASS()
class URICSettingsWidget : public UUserWidget
{
    GENERATED_BODY()

protected:
    virtual void NativeConstruct() override;
};

UCLASS()
class URICGraphicsSettingsWidget : public UUserWidget
{
    GENERATED_BODY()

protected:
    virtual void NativeOnInitialized() override;
    virtual void NativeConstruct() override;

private:
    UFUNCTION()
    void SelectQuality(float Value);

    UFUNCTION()
    void SynchronizeDefaultQuality();

    void UpdateQualityLabel(int32 Level);
};

UCLASS()
class URICMainMenuWidget : public UUserWidget
{
    GENERATED_BODY()

protected:
    virtual void NativeConstruct() override;

private:
    UFUNCTION()
    void StartCampaign();
};

UCLASS()
class URICSoundSettingsWidget : public UUserWidget
{
    GENERATED_BODY()

protected:
    virtual void NativeConstruct() override;

private:
    UFUNCTION()
    void PreviewMusicVolume(float Value);
};
