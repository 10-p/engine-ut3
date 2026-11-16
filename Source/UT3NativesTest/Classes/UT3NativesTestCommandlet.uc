/**
 * Calls the profile and achievement natives of UTProfileSettings with fixed arguments and logs every answer, one
 * line each, so that the log of retail's exe and the log of ours can be compared line by line
 * (tools/dev/natives-test.sh). Many of these natives are reconstructions; the rest are the 2008 source's.
 */
class UT3NativesTestCommandlet extends Commandlet;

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
	`log("NT end");
	return 0;
}
