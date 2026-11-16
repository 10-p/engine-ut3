/**
 * Calls the profile and achievement natives of UTProfileSettings with fixed arguments and logs every answer, one
 * line each, so that the log of retail's exe and the log of ours can be compared line by line
 * (tools/dev/natives-test.sh). Many of these natives are reconstructions; the rest are the 2008 source's.
 */
class UT3NativesTestCommandlet extends Commandlet
	dependson(UTUIFrontEnd_SettingsVideoAdvanced);

/** Every value of the advanced video page but the field of view (it asks the player). */
function LogVideoSettings(UTUIFrontEnd_SettingsVideoAdvanced Page, string What)
{
	local int i;
	local string S;

	for (i = 0; i <= PVS_ShadowFilterQualityBias; i++)
	{
		if (i != PVS_PlayerFOV)
		{
			S = S $ " " $ Page.GetVideoSettingValue(EPossibleVideoSettings(i));
		}
	}
	`log("NT video " $ What $ S);
}

/** Gives the page all of its settings at once, as its Accept does (values in the order of the enum, -9 = left out). */
function SetVideoSettings(UTUIFrontEnd_SettingsVideoAdvanced Page, array<int> Values)
{
	local array<EPossibleVideoSettings> Settings;
	local array<int> Given;
	local int i;

	for (i = 0; i < Values.Length; i++)
	{
		if (Values[i] != -9 && i != PVS_PlayerFOV)
		{
			Settings.AddItem(EPossibleVideoSettings(i));
			Given.AddItem(Values[i]);
		}
	}
	Page.SetVideoSettingValueArray(Settings, Given);
}

/**
 * The advanced video page's natives: two full sets of values as its Accept gives them (world detail custom first),
 * a world detail level alone, motion blur alone and the page's reset, each read back. Writes the tree's
 * [SystemSettings] (natives-test.sh puts the ini back).
 */
function TestVideoSettings()
{
	local UTUIFrontEnd_SettingsVideoAdvanced Page;
	local array<int> V;

	Page = new(self) class'UTUIFrontEnd_SettingsVideoAdvanced';
	// the same start in every tree: the top levels
	Page.SetVideoSettingValue(PVS_WorldDetail, 5);
	Page.SetVideoSettingValue(PVS_TextureDetail, 5);
	LogVideoSettings(Page, "start");
	// screen %, texture, world, 5 quality sliders, vsync, smoothing, fov, motion blur, first direct, the 23 direct
	V.Length = 0;
	V.AddItem(100); V.AddItem(5); V.AddItem(0); V.AddItem(-9); V.AddItem(-9); V.AddItem(-9); V.AddItem(-9); V.AddItem(-9);
	V.AddItem(0); V.AddItem(0); V.AddItem(-9); V.AddItem(0); V.AddItem(-9);
	V.AddItem(1); V.AddItem(1); V.AddItem(1); V.AddItem(1); V.AddItem(1); V.AddItem(1); V.AddItem(1); V.AddItem(-9);
	V.AddItem(1); V.AddItem(1); V.AddItem(1); V.AddItem(1); V.AddItem(1); V.AddItem(1); V.AddItem(2); V.AddItem(1);
	V.AddItem(1); V.AddItem(-9); V.AddItem(1); V.AddItem(0); V.AddItem(1); V.AddItem(0); V.AddItem(1);
	V[2] = -9; SetVideoSettings(Page, V);
	`log("NT video world detail before " $ Page.GetVideoSettingValue(PVS_WorldDetail));
	V[2] = 0; SetVideoSettings(Page, V);
	LogVideoSettings(Page, "top");

	V.Length = 0;
	V.AddItem(80); V.AddItem(3); V.AddItem(0); V.AddItem(-9); V.AddItem(-9); V.AddItem(-9); V.AddItem(-9); V.AddItem(-9);
	V.AddItem(1); V.AddItem(0); V.AddItem(-9); V.AddItem(1); V.AddItem(-9);
	V.AddItem(0); V.AddItem(0); V.AddItem(0); V.AddItem(0); V.AddItem(0); V.AddItem(0); V.AddItem(1); V.AddItem(1);
	V.AddItem(0); V.AddItem(0); V.AddItem(0); V.AddItem(0); V.AddItem(0); V.AddItem(0); V.AddItem(1); V.AddItem(0);
	V.AddItem(0); V.AddItem(0); V.AddItem(0); V.AddItem(2); V.AddItem(0); V.AddItem(-3); V.AddItem(0);
	SetVideoSettings(Page, V);
	LogVideoSettings(Page, "low");

	Page.SetVideoSettingValue(PVS_WorldDetail, 4);
	LogVideoSettings(Page, "level4");
	Page.SetVideoSettingValue(PVS_EnableMotionBlur, 0);
	LogVideoSettings(Page, "noblur");
	Page.SetVideoSettingValue(PVS_EnableMotionBlur, 1);
	Page.ResetToDefaults();
	LogVideoSettings(Page, "reset");
}

/** Every achievement native on a fresh profile, before and after a cheat is turned on (twice: said once). */
function TestAwardLock()
{
	local int Pass, V;
	local bool B;
	local UTProfileSettings P;

	for (Pass = 0; Pass < 2; Pass++)
	{
		if (Pass == 1)
		{
			class'Engine'.static.CheatWasEnabled();
			class'Engine'.static.CheatWasEnabled();
		}
		P = new(self) class'UTProfileSettings';
		P.SetToDefaults();
		`log("NT lock " $ Pass $ " setvalue " $ P.SetAchievementValue(2, 1));
		`log("NT lock " $ Pass $ " bytecount " $ P.UpdateAchievementByteCount(2, 0));
		`log("NT lock " $ Pass $ " count " $ P.UpdateAchievementCount(2, 1));
		`log("NT lock " $ Pass $ " bitmask " $ P.UpdateAchievementBitMask(2, 1));
		`log("NT lock " $ Pass $ " aroundtheworld " $ P.UpdateAroundTheWorld(3) $ " " $ P.CheckAroundTheWorldMap(3));
		`log("NT lock " $ Pass $ " backofmyhand " $ P.UpdateLikeTheBackOfMyHand(3) $ " " $ P.CheckLikeTheBackOfMyHandMap(3));
		`log("NT lock " $ Pass $ " getiton " $ P.UpdateGetItOn(3));
		`log("NT lock " $ Pass $ " mixitup " $ P.IncrementMixItUp(1, 1) $ " " $ P.CheckMixItUp(1, 1));
		`log("NT lock " $ Pass $ " getalife " $ P.IncrementGetALife());
		`log("NT lock " $ Pass $ " jackofalltrades " $ P.CheckJackOfAllTradesBitmask(1) $ " spiceoflife " $ P.CheckSpiceOfLifeBitmask(1));
		V = -1; B = P.GetAchievementValue(2, V);
		`log("NT lock " $ Pass $ " value " $ B $ " " $ V);
		V = -1; B = P.GetAchievementUnlockCriteria(2, V);
		`log("NT lock " $ Pass $ " criteria " $ B $ " " $ V);
	}
}

event int Main(string Params)
{
	local UTProfileSettings P;
	local int Id, V, i, j, Ctx;
	local float F;
	local string S;
	local bool B;
	local name N;

	P = new(self) class'UTProfileSettings';
	P.SetToDefaults();
	`log("NT begin, " $ P.ProfileMappings.Length $ " mappings, " $ P.ProfileSettings.Length $ " settings");

	// every achievement (the natives take its index, EUTGameAchievements, not its profile setting id) and the ones
	// beside them: what it is, then counted up by bytes and bits
	for (Id = 0; Id <= 61; Id++)
	{
		V = -1; B = P.GetAchievementUnlockType(Id, V);
		`log("NT unlocktype " $ Id $ " " $ B $ " " $ V);
		V = -1; B = P.GetAchievementUnlockCriteria(Id, V);
		`log("NT criteria " $ Id $ " " $ B $ " " $ V);
		B = P.UpdateAchievementByteCount(Id, 3);
		V = -1; P.GetAchievementValue(Id, V);
		`log("NT bytecount3 " $ Id $ " " $ B $ " " $ V);
		B = P.UpdateAchievementByteCount(Id, 1);
		V = -1; P.GetAchievementValue(Id, V);
		`log("NT bytecount1 " $ Id $ " " $ B $ " " $ V);
		B = P.UpdateAchievementCount(Id, 2);
		V = -1; P.GetAchievementValue(Id, V);
		`log("NT count2 " $ Id $ " " $ B $ " " $ V);
		B = P.UpdateAchievementBitMask(Id, 0x29);
		V = -1; P.GetAchievementValue(Id, V);
		`log("NT bitmask " $ Id $ " " $ B $ " " $ V $ " bits " $ P.CountBits64InAchivementValue(Id));
	}

	// the map achievements, every third map context first
	for (Ctx = 0; Ctx < 70; Ctx++)
	{
		if (Ctx % 3 == 0)
		{
			`log("NT aroundtheworld update " $ Ctx $ " " $ P.UpdateAroundTheWorld(Ctx));
			`log("NT backofmyhand update " $ Ctx $ " " $ P.UpdateLikeTheBackOfMyHand(Ctx));
			`log("NT getiton update " $ Ctx $ " " $ P.UpdateGetItOn(Ctx));
		}
		`log("NT aroundtheworld check " $ Ctx $ " " $ P.CheckAroundTheWorldMap(Ctx));
		`log("NT backofmyhand check " $ Ctx $ " " $ P.CheckLikeTheBackOfMyHandMap(Ctx));
	}

	// game types and kinds of achievement
	for (i = 0; i < 10; i++)
	{
		for (j = 0; j < 4; j++)
		{
			`log("NT mixitup " $ i $ " " $ j $ " increment " $ P.IncrementMixItUp(i, j) $ " check " $ P.CheckMixItUp(i, j));
		}
	}
	for (i = 0; i < 40; i++)
	{
		`log("NT jackofalltrades " $ i $ " " $ P.CheckJackOfAllTradesBitmask(i));
		`log("NT spiceoflife " $ i $ " " $ P.CheckSpiceOfLifeBitmask(i));
	}
	for (i = 0; i < 25; i++)
	{
		`log("NT getalife " $ i $ " " $ P.IncrementGetALife());
	}

	// every profile setting by its name, in each of the four ways
	for (i = 0; i < P.ProfileMappings.Length; i++)
	{
		N = P.ProfileMappings[i].Name;
		V = -1; B = P.GetProfileSettingValueIntByName(N, V);
		`log("NT setting int " $ N $ " " $ B $ " " $ V);
		F = -1.0; B = P.GetProfileSettingValueFloatByName(N, F);
		`log("NT setting float " $ N $ " " $ B $ " " $ F);
		S = "-"; B = P.GetProfileSettingValueStringByName(N, S);
		`log("NT setting string " $ N $ " " $ B $ " " $ S);
		V = -1; B = P.GetProfileSettingValueIdByName(N, V);
		`log("NT setting id " $ N $ " " $ B $ " " $ V);
	}
	V = -1; B = P.GetProfileSettingValueIntByName('NoSuchSetting', V);
	`log("NT setting int NoSuchSetting " $ B $ " " $ V);

	// what all of the above left in the achievements
	for (Id = 0; Id <= 61; Id++)
	{
		V = -1; B = P.GetAchievementValue(Id, V);
		`log("NT final " $ Id $ " " $ B $ " " $ V);
	}
	TestVideoSettings();
	// last: a cheat stops award progress for the rest of the session
	TestAwardLock();
	`log("NT end");
	return 0;
}
