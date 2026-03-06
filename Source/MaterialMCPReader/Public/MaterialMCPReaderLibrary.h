#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Dom/JsonObject.h"
#include "MaterialMCPReaderLibrary.generated.h"

class UMaterial;
class UMaterialExpression;

UCLASS()
class MATERIALMCPREADER_API UMaterialMCPReaderLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    /** Returns JSON describing all expression nodes in a base material. */
    UFUNCTION(BlueprintCallable, Category = "MaterialMCPReader")
    static FString GetAllExpressions(const FString& AssetPath);

    /** Returns JSON with full property reflection, inputs, and outputs for a single expression. */
    UFUNCTION(BlueprintCallable, Category = "MaterialMCPReader")
    static FString GetExpressionDetails(const FString& AssetPath, const FString& ExpressionName);

    /** Returns JSON with the complete connection graph (all wires) of a material. */
    UFUNCTION(BlueprintCallable, Category = "MaterialMCPReader")
    static FString GetFullConnectionGraph(const FString& AssetPath);

    /** Disconnects inputs or outputs on a named expression. Returns JSON listing what was disconnected. */
    UFUNCTION(BlueprintCallable, Category = "MaterialMCPReader")
    static FString DisconnectExpression(const FString& AssetPath, const FString& ExpressionName,
        const FString& InputName, bool bDisconnectOutputs);

    /** Build entire graph from JSON spec in a single undo transaction. */
    UFUNCTION(BlueprintCallable, Category = "MaterialMCPReader")
    static FString BuildMaterialGraph(const FString& AssetPath, const FString& GraphSpecJson, bool bClearExisting);

    /** Begin a named undo transaction for batching edits. */
    UFUNCTION(BlueprintCallable, Category = "MaterialMCPReader")
    static void BeginMaterialTransaction(const FString& TransactionName);

    /** End the current undo transaction. */
    UFUNCTION(BlueprintCallable, Category = "MaterialMCPReader")
    static void EndMaterialTransaction();

    /** Export complete material graph to JSON string (round-trippable with BuildMaterialGraph). */
    UFUNCTION(BlueprintCallable, Category = "MaterialMCPReader")
    static FString ExportMaterialGraph(const FString& AssetPath);

    /** Import material graph from JSON string. Mode: "overwrite" or "merge". */
    UFUNCTION(BlueprintCallable, Category = "MaterialMCPReader")
    static FString ImportMaterialGraph(const FString& AssetPath, const FString& GraphJson, const FString& Mode);

    /** Validate material graph health. Returns JSON with issues found. If bFixIssues, attempts auto-fixes. */
    UFUNCTION(BlueprintCallable, Category = "MaterialMCPReader")
    static FString ValidateMaterial(const FString& AssetPath, bool bFixIssues);

    /** Render material preview to PNG file. Returns JSON with file path. */
    UFUNCTION(BlueprintCallable, Category = "MaterialMCPReader")
    static FString RenderMaterialPreview(const FString& AssetPath, int32 Resolution);

    /** Get material thumbnail as base64-encoded PNG. */
    UFUNCTION(BlueprintCallable, Category = "MaterialMCPReader")
    static FString GetMaterialThumbnail(const FString& AssetPath, int32 Resolution);

    /** Create a Custom HLSL expression node with inputs, outputs, and code in one call. */
    UFUNCTION(BlueprintCallable, Category = "MaterialMCPReader")
    static FString CreateCustomHLSLNode(const FString& AssetPath, const FString& Code,
        const FString& Description, const FString& OutputType,
        const FString& InputsJson, const FString& AdditionalOutputsJson,
        int32 PosX, int32 PosY);

    /** Get Material Layer or Material Layer Blend info. */
    UFUNCTION(BlueprintCallable, Category = "MaterialMCPReader")
    static FString GetMaterialLayerInfo(const FString& AssetPath);

private:
    /** Load a UMaterial from an asset path. Returns nullptr on failure. */
    static UMaterial* LoadBaseMaterial(const FString& AssetPath);

    /** Serialize a single expression node to JSON. */
    static TSharedPtr<FJsonObject> SerializeExpression(const UMaterialExpression* Expression);

    /** Create a condensed JSON error response. */
    static FString MakeErrorJson(const FString& ErrorMessage);
};
