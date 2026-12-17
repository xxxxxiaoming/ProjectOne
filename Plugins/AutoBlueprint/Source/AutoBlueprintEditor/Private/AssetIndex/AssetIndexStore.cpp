#include "AssetIndex/AssetIndexStore.h"

#include "AssetIndex/WidgetIndex.h"
#include "AutoBlueprintText.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Writeback/LayoutExport.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace AutoBlueprint::AssetIndex
{
	FString IndexFilename()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), TEXT("UIBlueprintResources/AssetIndex.json"));
	}

	void FIndexRecord::MergeMissing(const FIndexRecord& Previous)
	{
		if (WidgetProperties || Previous.WidgetProperties)
		{
			return;
		}

		if (Size.X <= 0 || Size.Y <= 0)
		{
			Size = Previous.Size;
		}

		if (!bKnownImport)
		{
			SourceFile = Previous.SourceFile;
			SourceHash = Previous.SourceHash;
		}
		else if (SourceFile.IsEmpty() && !SourceHash.IsEmpty() && SourceHash == Previous.SourceHash)
		{
			SourceFile = Previous.SourceFile;
		}
	}

	static FString PropertyText(const TSharedPtr<FJsonObject>& Properties, const FString& Key)
	{
		FString Json;

		if (Properties && Properties->HasField(Key))
		{
			// Wrap scalar and compound fields alike so the preview distinguishes empty strings from missing values.
			const TArray<TSharedPtr<FJsonValue>> Values = { Properties->Values.FindChecked(Key) };

			FJsonSerializer::Serialize(Values, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json));
			Json = Json.Mid(1, Json.Len() - 2);
		}

		return Json;
	}

	FString FIndexRecord::ChangesFrom(const FIndexRecord& Previous) const
	{
		// Unchanged records in a merged snapshot share their immutable properties.
		if (WidgetProperties && WidgetProperties == Previous.WidgetProperties && bReusable == Previous.bReusable)
		{
			return FString();
		}

		FString Changes;

		auto Compare = [&Changes](const TCHAR* Field, const FString& Before, const FString& After)
		{
			if (!Before.Equals(After, ESearchCase::CaseSensitive))
			{
				Changes += FString::Printf(TEXT("\n    %s   %s → %s"), Field,
					Before.IsEmpty() ? TEXT("—") : *Before, After.IsEmpty() ? TEXT("—") : *After);
			}
		};

		if (WidgetProperties || Previous.WidgetProperties)
		{
			Compare(TEXT("type"), Previous.WidgetProperties ? TEXT("WidgetBlueprint") : TEXT("Texture2D"),
				WidgetProperties ? TEXT("WidgetBlueprint") : TEXT("Texture2D"));
			Compare(TEXT("is_reusable"), Previous.bReusable ? TEXT("true") : TEXT("false"), bReusable ? TEXT("true") : TEXT("false"));

			for (const TCHAR* Key : { TEXT("class_path"), TEXT("description"), TEXT("tags"), TEXT("design_size"),
				TEXT("named_slots"), TEXT("exposed_properties"), TEXT("preview_file") })
			{
				Compare(Key, PropertyText(Previous.WidgetProperties, Key), PropertyText(WidgetProperties, Key));
			}

			return Changes;
		}

		Compare(TEXT("source_file"), Previous.SourceFile, SourceFile);
		Compare(TEXT("source_hash (MD5)"), Previous.SourceHash, SourceHash);
		Compare(TEXT("width"), Previous.Size.X ? FString::FromInt(Previous.Size.X) : FString(), Size.X ? FString::FromInt(Size.X) : FString());
		Compare(TEXT("height"), Previous.Size.Y ? FString::FromInt(Previous.Size.Y) : FString(), Size.Y ? FString::FromInt(Size.Y) : FString());

		return Changes;
	}

	static FString AssetName(const FString& Path)
	{
		return FPackageName::ObjectPathToObjectName(Path);
	}

	static bool ReadProperties(const FJsonObject& Object, FIndexRecord& Record)
	{
		int32 Count = 0;

		if (Object.HasField(TEXT("source_file")))
		{
			if (!Object.HasTypedField<EJson::String>(TEXT("source_file")))
			{
				return false;
			}

			Record.SourceFile = Object.GetStringField(TEXT("source_file"));

			const FString& Path = Record.SourceFile;

			if (Path.IsEmpty() || !FPaths::IsRelative(Path) || Path.Contains(TEXT("\\")) || Path.Contains(TEXT(":"))
				|| Path.Contains(TEXT("//")) || Path.EndsWith(TEXT("/")) || (TEXT("/") + Path + TEXT("/")).Contains(TEXT("/../"))
				|| (TEXT("/") + Path + TEXT("/")).Contains(TEXT("/./")))
			{
				return false;
			}

			++Count;
		}

		if (Object.HasField(TEXT("source_hash")))
		{
			if (!Object.HasTypedField<EJson::String>(TEXT("source_hash"))
				|| !Object.HasTypedField<EJson::String>(TEXT("hash_algorithm"))
				|| !Object.GetStringField(TEXT("hash_algorithm")).Equals(TEXT("MD5"), ESearchCase::CaseSensitive))
			{
				return false;
			}

			Record.SourceHash = Object.GetStringField(TEXT("source_hash"));

			if (Record.SourceHash.Len() != 32)
			{
				return false;
			}

			for (const TCHAR Digit : Record.SourceHash)
			{
				if (!FChar::IsHexDigit(Digit))
				{
					return false;
				}
			}

			Count += 2;
		}

		if (Object.HasField(TEXT("width")))
		{
			if (!Object.HasTypedField<EJson::Number>(TEXT("width")) || !Object.HasTypedField<EJson::Number>(TEXT("height")))
			{
				return false;
			}

			const double Width = Object.GetNumberField(TEXT("width"));
			const double Height = Object.GetNumberField(TEXT("height"));

			if (!(Width >= 1 && Width <= MAX_int32 && Height >= 1 && Height <= MAX_int32)
				|| Width != int32(Width) || Height != int32(Height))
			{
				return false;
			}

			Record.Size = FIntPoint(int32(Width), int32(Height));
			Count += 2;
		}

		// Refuse unknown fields so an older editor cannot silently discard newer data.
		return Count == Object.Values.Num();
	}

	static bool UniqueKeys(const FString& Json)
	{
		const auto Reader = TJsonReaderFactory<>::Create(Json);
		TArray<TSet<FString>> Keys;
		TArray<bool> Objects;
		bool bReadingPropertiesByName = false;
		EJsonNotation Token;

		while (Reader->ReadNext(Token))
		{
			if (Token == EJsonNotation::Error)
			{
				return false;
			}

			if (Token == EJsonNotation::ObjectEnd || Token == EJsonNotation::ArrayEnd)
			{
				if (Keys.IsEmpty())
				{
					return false;
				}

				Objects.Pop();
				Keys.Pop();
				continue;
			}

			if (!Keys.IsEmpty() && Objects.Last())
			{
				const FString& Key = Reader->GetIdentifier();
				bool bDuplicate = false;

				// FString maps ignore case, but JSON field names and the offline reader do not.
				const bool bFreeKey = Keys.Num() == 2 || (Keys.Num() == 5 && bReadingPropertiesByName);

				if (!bFreeKey && !Key.Equals(Key.ToLower(), ESearchCase::CaseSensitive))
				{
					return false;
				}

				if (Keys.Num() == 4)
				{
					bReadingPropertiesByName = Key == TEXT("exposed_properties");
				}

				Keys.Last().Add(Key, &bDuplicate);
				if (bDuplicate)
				{
					return false;
				}
			}

			if (Token == EJsonNotation::ObjectStart || Token == EJsonNotation::ArrayStart)
			{
				Objects.Add(Token == EJsonNotation::ObjectStart);
				Keys.AddDefaulted();

				if (Keys.Num() > 6)
				{
					return false;
				}
			}
		}

		return Keys.IsEmpty() && Reader->GetErrorMessage().IsEmpty();
	}

	static bool Decode(const TArray<uint8>& Bytes, FRecords& Records)
	{
		if (Bytes.IsEmpty() || Bytes.Contains(0))
		{
			return false;
		}

		const FUTF8ToTCHAR Decoded(reinterpret_cast<const UTF8CHAR*>(Bytes.GetData()), Bytes.Num());
		const FString Json(Decoded.Length(), Decoded.Get());
		const FTCHARToUTF8 Encoded(*Json);
		TSharedPtr<FJsonObject> Root;

		if (Encoded.Length() != Bytes.Num() || FMemory::Memcmp(Encoded.Get(), Bytes.GetData(), Bytes.Num()) != 0
			|| !UniqueKeys(Json) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root)
			|| !Root || Root->Values.Num() != 2 || !Root->HasTypedField<EJson::Number>(TEXT("version"))
			|| Root->GetNumberField(TEXT("version")) != 1 || !Root->HasTypedField<EJson::Object>(TEXT("assets")))
		{
			return false;
		}

		for (const auto& Pair : Root->GetObjectField(TEXT("assets"))->Values)
		{
			if (Pair.Value->Type != EJson::Object || !Pair.Key.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive)
				|| Pair.Key.Len() >= NAME_SIZE || !FPackageName::IsValidObjectPath(Pair.Key)
				|| Pair.Key.Contains(TEXT(":")) || Pair.Key.EndsWith(TEXT(".")))
			{
				return false;
			}

			const auto& Item = Pair.Value->AsObject();

			if (!Item->HasTypedField<EJson::String>(TEXT("name"))
				|| !Item->HasTypedField<EJson::String>(TEXT("object_path")) || !Item->HasTypedField<EJson::String>(TEXT("type"))
				|| !Item->HasTypedField<EJson::Object>(TEXT("properties")) || !Pair.Key.Contains(TEXT("."))
				|| !Item->GetStringField(TEXT("object_path")).Equals(Pair.Key, ESearchCase::CaseSensitive)
				|| !Item->GetStringField(TEXT("name")).Equals(AssetName(Pair.Key), ESearchCase::CaseSensitive))
			{
				return false;
			}

			const FString Type = Item->GetStringField(TEXT("type"));
			FIndexRecord& Record = Records.Add(Pair.Key);

			if (Type.Equals(TEXT("WidgetBlueprint"), ESearchCase::CaseSensitive))
			{
				if (Item->Values.Num() != 5 || !Item->HasTypedField<EJson::Boolean>(TEXT("is_reusable")))
				{
					return false;
				}

				Record.bReusable = Item->GetBoolField(TEXT("is_reusable"));
				Record.WidgetProperties = Item->GetObjectField(TEXT("properties"));

				if (!ValidWidgetProperties(Pair.Key, Record))
				{
					return false;
				}
			}
			else if (!Type.Equals(TEXT("Texture2D"), ESearchCase::CaseSensitive) || Item->Values.Num() != 4
				|| !ReadProperties(*Item->GetObjectField(TEXT("properties")), Record))
			{
				return false;
			}
		}

		return true;
	}

	static bool SameContents(const FRecords& Before, const FRecords& After)
	{
		if (Before.Num() != After.Num())
		{
			return false;
		}

		for (const auto& Pair : Before)
		{
			const FIndexRecord* Current = After.Find(Pair.Key);

			if (!Current || !Current->ChangesFrom(Pair.Value).IsEmpty())
			{
				return false;
			}
		}

		return true;
	}

	static FString Encode(const FRecords& Records)
	{
		TArray<FString> Paths;
		FString Json;
		auto Writer = TJsonWriterFactory<>::Create(&Json);

		Records.GetKeys(Paths);
		Paths.Sort();

		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("version"), 1);
		Writer->WriteObjectStart(TEXT("assets"));

		for (const FString& Path : Paths)
		{
			const FIndexRecord& Item = Records.FindChecked(Path);

			Writer->WriteObjectStart(Path);
			Writer->WriteValue(TEXT("name"), AssetName(Path));
			Writer->WriteValue(TEXT("object_path"), Path);

			if (Item.WidgetProperties)
			{
				const TSharedPtr<FJsonValue> Properties = MakeShared<FJsonValueObject>(Item.WidgetProperties);

				Writer->WriteValue(TEXT("type"), TEXT("WidgetBlueprint"));
				Writer->WriteValue(TEXT("is_reusable"), Item.bReusable);
				FJsonSerializer::Serialize(Properties, TEXT("properties"), Writer, false);
				Writer->WriteObjectEnd();
				continue;
			}

			Writer->WriteValue(TEXT("type"), TEXT("Texture2D"));
			Writer->WriteObjectStart(TEXT("properties"));

			if (!Item.SourceFile.IsEmpty())
			{
				Writer->WriteValue(TEXT("source_file"), Item.SourceFile);
			}

			if (!Item.SourceHash.IsEmpty())
			{
				Writer->WriteValue(TEXT("source_hash"), Item.SourceHash);
				Writer->WriteValue(TEXT("hash_algorithm"), TEXT("MD5"));
			}

			if (Item.Size.X > 0 && Item.Size.Y > 0)
			{
				Writer->WriteValue(TEXT("width"), Item.Size.X);
				Writer->WriteValue(TEXT("height"), Item.Size.Y);
			}

			Writer->WriteObjectEnd();
			Writer->WriteObjectEnd();
		}

		Writer->WriteObjectEnd();
		Writer->WriteObjectEnd();
		Writer->Close();

		return Json.Replace(TEXT("\r\n"), TEXT("\n")) + TEXT("\n");
	}

	bool FSnapshot::Matches(const FString& File) const
	{
		TArray<uint8> Current;

		return bExists ? FFileHelper::LoadFileToArray(Current, *File) && Current == Bytes
			: !FPaths::FileExists(File) && !FPaths::DirectoryExists(File);
	}

	bool ReadIndex(const FString& File, FSnapshot& Snapshot, FString& Error)
	{
		Snapshot = FSnapshot();
		Snapshot.bExists = FPaths::FileExists(File);

		if (FPaths::DirectoryExists(File) || (Snapshot.bExists && !FFileHelper::LoadFileToArray(Snapshot.Bytes, *File)))
		{
			Error = Ui(TEXT("Cannot read the index."), TEXT("无法读取索引。"));
			return false;
		}

		if (Snapshot.bExists && !Decode(Snapshot.Bytes, Snapshot.Records))
		{
			Error = Ui(TEXT("Invalid or incompatible index. Restore a valid version 1 file."), TEXT("索引损坏或版本不兼容，请恢复有效的版本 1 文件。"));
			return false;
		}

		return true;
	}

	// Updated contains the complete index after a save, rebuild, or explicit cleanup.
	EWriteResult WriteIndex(const FString& File, const FSnapshot& Original, const FRecords& Updated, FString& Error)
	{
		IFileManager& Files = IFileManager::Get();

		if (!Original.Matches(File))
		{
			// content of target JSON file has been changed, can not overwrite directly.
			return EWriteResult::Changed;
		}

		if (Original.bExists && Files.IsReadOnly(*File))
		{
			Error = Ui(TEXT("The index is read-only."), TEXT("索引文件只读。"));
			return EWriteResult::Failed;
		}

		if (Original.bExists && SameContents(Original.Records, Updated))
		{
			return EWriteResult::Success;
		}

		const FString Directory = FPaths::GetPath(File);
		const FString Temp = Directory / (FGuid::NewGuid().ToString() + TEXT(".tmp")); // create a .tmp file under the same directory.
		const FString Json = Encode(Updated);
		const FTCHARToUTF8 Utf8(*Json);
		TArray<uint8> Bytes;

		Bytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());

		ON_SCOPE_EXIT
		{
			Files.Delete(*Temp, false);
		};

		FSnapshot Check;

		if ((!Files.DirectoryExists(*Directory) && !Files.MakeDirectory(*Directory, true))
			|| !FFileHelper::SaveArrayToFile(Bytes, *Temp, &Files, FILEWRITE_NoReplaceExisting)
			|| !ReadIndex(Temp, Check, Error) || Check.Bytes != Bytes)
		{
			Error = Ui(TEXT("Cannot write or validate the temporary index."), TEXT("无法写入或验证临时索引。"));
			return EWriteResult::Failed;
		}

		if (!Original.Matches(File))
		{
			return EWriteResult::Changed;
		}

		std::error_code Status;

		if (Original.bExists)
		{
			std::filesystem::rename(WritebackFile::NativePath(Temp), WritebackFile::NativePath(File), Status);

			if (!Status)
			{
				return EWriteResult::Success;
			}
		}
		else
		{
#if PLATFORM_WINDOWS
			if (::MoveFileW(*Temp, *File))
#else
			std::filesystem::create_hard_link(WritebackFile::NativePath(Temp), WritebackFile::NativePath(File), Status);
			if (!Status)
#endif
			{
				return EWriteResult::Success;
			}

			if (Files.FileExists(*File))
			{
				return EWriteResult::Changed;
			}
		}

		Error = Ui(TEXT("Cannot publish the index. Check file permissions and locks."), TEXT("无法替换索引，请检查文件权限及占用情况。"));
		return EWriteResult::Failed;
	}

	//@File: path of AssetIndex.json
	bool MergeSaved(const FString& File, const FRecords& Saved, FString& Error)
	{
		for (int32 Attempt = 0; Attempt < 3; ++Attempt)
		{
			FSnapshot Original;

			// Get asset indices already in AssetIndex.json
			if (!ReadIndex(File, Original, Error))
			{
				return false;
			}

			FRecords Updated = Original.Records;

			// Merge new asset indices.
			for (const auto& Pair : Saved)
			{
				FIndexRecord Item = Pair.Value;

				if (const FIndexRecord* Previous = Original.Records.Find(Pair.Key))
				{
					Item.MergeMissing(*Previous);
				}

				Updated.Add(Pair.Key, MoveTemp(Item));
			}

			const EWriteResult Result = WriteIndex(File, Original, Updated, Error);

			if (Result != EWriteResult::Changed)
			{
				return Result == EWriteResult::Success;
			}
		}

		Error = Ui(TEXT("The index keeps changing. Retry the save or rebuild."), TEXT("索引持续变化，请重试保存或重建。"));
		return false;
	}
}
