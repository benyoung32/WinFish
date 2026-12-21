#include "APGameController.h"
#include "APDefinitions.h"
#include "WinFishApp.h"
#include "Board.h"
#include "Alien.h"
#include "Fish.h"
#include "Breeder.h"
#include "Oscar.h"
#include "Penta.h"
#include "Ultra.h"
#include "Grubber.h"
#include "Gekko.h"
#include "ProfileMgr.h"
#include "SlotData.h"
#include "Res.h"
#include <SexyAppFramework/WidgetManager.h>
#include <SexyAppFramework/Debug.h>
#include <algorithm>

using namespace Sexy;

extern int gFoodType;
extern int gFoodLimit;

const int DEATH_LINK = 666;

APGameController::APGameController(WinFishApp* theApp, APBridge* theBridge) :
	mApp(theApp),
	mBridge(theBridge),
	mNotificationCooldown(0),
	mTrapCooldown(0),
	mFishDeathsCounter(0),
	mSuppressDeathLink(false),
	mLastAlien(ALIEN_NONE)
{
}

UserProfile* APGameController::GetProfile() const
{
	return mApp->mCurrentProfile;
}

int APGameController::GetPetSlots() const
{
	UserProfile* aProfile = GetProfile();
	if (aProfile == NULL)
		return 0;

	int aStart = 0;
	if (mBridge != NULL)
		aStart = mBridge->GetSlotData().mStartPetSlots;
	int aTotal = aStart + aProfile->mAPPetSlots;
	return aTotal > 24 ? 24 : aTotal;
}

int APGameController::GetPendingTrapsCount() const
{
	UserProfile* aProfile = GetProfile();
	if (aProfile == NULL)
		return 0;
	return (int)aProfile->mAPQueuedTraps.size();
}

void APGameController::Update()
{
	if (mApp->mBoard != NULL) {
		// timer updates if not paused
		if (mNotificationCooldown > 0 && !mApp->mBoard->mPause)
			mNotificationCooldown--;

		if (mTrapCooldown > 0 && !mApp->mBoard->mPause)
			mTrapCooldown--;
	}

	// process sent items
	std::vector<APSentItem> aSentItems;
	mBridge->PopSentItems(aSentItems);
	for (const APSentItem& aSent : aSentItems)
	{
		QueueNotification("Sent " + aSent.mItemName + " to " + aSent.mRecipientSlot + "!");
		SetLastCheck(aSent.mItemName, "Sent to " + aSent.mRecipientSlot + "!");
		CheckVictoryCondition();
	}
	// process received deathlinks
	std::vector<APDeathLink> aDeathLinks;
	mBridge->PopReceivedDeathLinks(aDeathLinks);
	if (mApp->mBoard != NULL)
		for (const APDeathLink& aDL : aDeathLinks)
			mPendingDeathLinks.push_back(aDL);
}

void APGameController::OnConnected(const std::string& theSlot, const std::string& theSeed)
{
	UserProfile* aProf = GetProfile();
	if (aProf != NULL && mBridge != NULL)
	{
		const SlotData& aSlotData = mBridge->GetSlotData();
		aProf->mAPSlotData = aSlotData.mRawJson;
		aProf->mAPUpgradeAvailability = aSlotData.mUpgradeAvailability;

		bool aHasAnyTank = false;
		for (int i = 0; i < 4; i++)
		{
			if (aProf->mAPUnlockedTanks[i])
			{
				aHasAnyTank = true;
				break;
			}
		}

		if (!aHasAnyTank)
		{
			int aStartTank = aSlotData.GetStartingTank();

			aProf->mAPUnlockedTanks[aStartTank - 1] = true;
			aProf->mTank = aStartTank;
			aProf->mAPTankLevels[aStartTank - 1] = 1;
		}

		aProf->m0xb4 = GetPetSlots();
		mApp->SaveCurrentUserData();
	}

	if (mApp->mBoard != NULL)
	{
		ApplyUpgradeAvailabilities(mApp->mBoard);
	}

	QueueNotification("Connected to Archipelago!");
}

void APGameController::ResetSession()
{
	mNotificationQueue.clear();
	mNotificationCooldown = 0;
	mTrapCooldown = 0;
	mFishDeathsCounter = 0;
	mSuppressDeathLink = false;
	ClearLastCheck();
}

void APGameController::OnItemReceived(const APReceivedItem& theItem)
{
	UserProfile* aProfile = GetProfile();
	if (aProfile == NULL)
		return;

	Board* aBoard = mApp->mBoard;
	APItem anAPItem = theItem.mItem;

	if (anAPItem >= APItem::TANK_1_UNLOCK && anAPItem <= APItem::TANK_4_UNLOCK)
	{
		int aTank = static_cast<int>(anAPItem);
		if (aTank >= 1 && aTank <= 4)
			aProfile->mAPUnlockedTanks[aTank - 1] = true;
	}

	switch (anAPItem)
	{
	case APItem::FOOD_QUALITY:
		aProfile->mAPFoodQuality = (std::min)(aProfile->mAPFoodQuality + 1, 2);
		ApplyUpgradeAvailabilities(aBoard);
		break;

	case APItem::FOOD_QUANTITY:
		aProfile->mAPFoodQuantity = (std::min)(aProfile->mAPFoodQuantity + 1, 8);
		ApplyUpgradeAvailabilities(aBoard);
		break;

	case APItem::PET_SLOT:
		aProfile->mAPPetSlots++;
		aProfile->m0xb4 = GetPetSlots();
		break;

	// TODO: allow this check to be affected by settings (should weapon upgrades give 2 lvls each or just 1)
	case APItem::WEAPON_UPGRADE:
		aProfile->mAPWeaponLevel++;
		ApplyUpgradeAvailabilities(aBoard);
		break;

	case APItem::STARTING_MONEY:
		aProfile->mAPStartingMoneyBonus += 100;
		if (aBoard != NULL)
		{
			// If already in a tank, grant the money directly
			aBoard->mMoney += 100;
			aBoard->UpdateMoneyLabelText();
		}
		break;

	case APItem::BONUS_LEVEL_TICKET:
		aProfile->mBonusLevelTickets++;
		break;
	case APItem::BONUS_STARTING_GUPPY:
		aProfile->mAPStartingGuppies++;
		break;

	case APItem::TRAP_ALIEN_ATTACK:
	case APItem::TRAP_FAMINE:
		aProfile->mAPQueuedTraps.push_back(anAPItem);
		break;

	default:
		// Check for pet items
		if (anAPItem >= APItem::STINKY && anAPItem <= APItem::WALTER)
		{
			int aPetIdx = static_cast<int>(anAPItem) - static_cast<int>(APItem::STINKY);
			if (aPetIdx >= 0 && aPetIdx < 24)
			{
				aProfile->UnlockPet(aPetIdx, true);
			}
		}
		break;
	}

	std::string anItemName = APItemToString(anAPItem);
	QueueNotification(std::string("Received: ") + anItemName + "!");
	SetLastCheck(anItemName, "Received for yourself!");

	mApp->SaveCurrentUserData();
}

void APGameController::ReportLocation(APLocation theLocation)
{
	mApp->CheckArchipelagoLocation(theLocation);
	CheckVictoryCondition();
}

void APGameController::ReportEggPiece(const LevelData& theLevel, int thePiece)
{
	APLocation aLoc = gEggPieceLocations[theLevel.mTank - 1][theLevel.mLevel - 1][thePiece - 1];
	ReportLocation(aLoc);
	SetLastCheck("Archipelago Item!", "This check has already been found!");
}

void APGameController::ReportTankComplete(const LevelData& theLevel)
{
	ReportLocation(gTankCompleteLocations[theLevel.mTank - 1]);
}

void APGameController::ReportTimeTrialComplete(const LevelData& theLevel)
{
	ReportLocation(gTimeTrialLocations[theLevel.mTank - 1]);
}

void APGameController::ReportChallengeComplete(const LevelData& theLevel)
{
	ReportLocation(gChallengeLocations[theLevel.mTank - 1]);
}

void APGameController::ReportCyrax()
{
	ReportLocation(APLocation::CYRAX);
}

void APGameController::ReportBonusPet(int theBonusPetIndex)
{
	if (theBonusPetIndex < 0 || theBonusPetIndex > 3)
		return;

	APLocation aLoc = gBonusPetLocations[theBonusPetIndex];
	if (mBridge != NULL && mBridge->IsLocationChecked(aLoc))
		SetLastCheck("Archipelago Item!", "This check has already been found!");
	else
		SetLastCheck("Archipelago Item!", "Location check sent to multiworld!");

	ReportLocation(aLoc);
}

void APGameController::ReportAlienDefeated(int theAlienType)
{
	if (mBridge == NULL || !mBridge->GetSlotData().mAliensanity)
		return;

	switch (theAlienType)
	{
	case ALIEN_STRONG_SYLV:
		ReportLocation(APLocation::DEFEAT_SYLVESTER);
		break;
	case ALIEN_BALROG:
		ReportLocation(APLocation::DEFEAT_BALROG);
		break;
	case ALIEN_GUS:
		ReportLocation(APLocation::DEFEAT_GUS);
		break;
	case ALIEN_DESTRUCTOR:
		ReportLocation(APLocation::DEFEAT_DESTRUCTOR);
		break;
	case ALIEN_PSYCHOSQUID:
		ReportLocation(APLocation::DEFEAT_PSYCHOSQUID);
		break;
	case ALIEN_ULYSEES:
		ReportLocation(APLocation::DEFEAT_ULYSSES);
		break;
	case ALIEN_BILATERUS:
		ReportLocation(APLocation::DEFEAT_BILATERUS);
		break;
	default:
		return;
	}
}

bool APGameController::CheckVictoryCondition()
{
	if (mBridge == NULL || mBridge->IsGoalSent())
		return false;

	bool victory =  mBridge->IsLocationChecked(APLocation::TANK_1_COMPLETE) &&
					mBridge->IsLocationChecked(APLocation::TANK_2_COMPLETE) &&
					mBridge->IsLocationChecked(APLocation::TANK_3_COMPLETE) &&
					mBridge->IsLocationChecked(APLocation::TANK_4_COMPLETE);
	
	if (mBridge->GetSlotData().mCyraxRequired)
	{
		victory = 	victory && 
					mBridge->IsLocationChecked(APLocation::CYRAX);
	}

	if (mBridge->GetSlotData().mChallengeModeRequired) 
	{ 
		victory =   victory &&
					mBridge->IsLocationChecked(APLocation::CHALLENGE_1_COMPLETE) &&
					mBridge->IsLocationChecked(APLocation::CHALLENGE_2_COMPLETE) &&
					mBridge->IsLocationChecked(APLocation::CHALLENGE_3_COMPLETE) &&
					mBridge->IsLocationChecked(APLocation::CHALLENGE_4_COMPLETE);
	}
	
	if (mBridge->GetSlotData().mTimeTrialRequired)
	{
		victory = 	victory &&   
					mBridge->IsLocationChecked(APLocation::TIME_TRIAL_1_COMPLETE) &&
					mBridge->IsLocationChecked(APLocation::TIME_TRIAL_2_COMPLETE) &&
					mBridge->IsLocationChecked(APLocation::TIME_TRIAL_3_COMPLETE) &&
					mBridge->IsLocationChecked(APLocation::TIME_TRIAL_4_COMPLETE);
	}
	
	if (victory)
	{
		mBridge->SendGoal();
		if (!mBridge->IsGoalSent())
			QueueNotification("Archipelago: Goal Achieved!");
		return true;
	}

	return false;
}

void APGameController::ApplyUpgradeAvailabilities(Board* theBoard)
{
	UserProfile* aProfile = GetProfile();
	if (theBoard == NULL || aProfile == NULL)
		return;

	int aFoodQuantity = aProfile->mAPFoodQuantity;
	int aFoodQuality = aProfile->mAPFoodQuality;
	int aWeaponLevel = aProfile->mAPWeaponLevel;

	// Set max upgrade limits based on items received from Archipelago
	theBoard->mMaxFoodLimit = 1 + aFoodQuantity;
	theBoard->mMaxFoodQuality = aFoodQuality;
	theBoard->mMaxWeaponUpgrade = (std::min)(12, 2 + aWeaponLevel);

	int aUpgradeAvailability = (aProfile->mAPUpgradeAvailability != 0)
		? aProfile->mAPUpgradeAvailability
		: (mBridge != NULL ? mBridge->GetSlotData().mUpgradeAvailability : UPGRADE_AVAILABILITY_INSTANT);

	static const int kUpgradeSlots[] = { SLOT_WEAPON, SLOT_FOODLIMIT, SLOT_FOODLVL };

	if (aUpgradeAvailability == UPGRADE_AVAILABILITY_INSTANT)
	{
		// Apply weapon upgrade level (base is 2, laser level = 2 + aWeaponLevel, max 12; Tank 5 uses aWeaponLevel + 4)
		if (theBoard->mTank == 5)
			theBoard->m0x3e4 = (std::min)(12, aWeaponLevel + 4);
		else if (aWeaponLevel > 0)
			theBoard->m0x3e4 = theBoard->mMaxWeaponUpgrade;

		// Apply food quality & quantity upgrades if received
		if (aFoodQuality > 0 && gFoodType < aFoodQuality)
			gFoodType = aFoodQuality;

		if (aFoodQuantity > 0 && gFoodLimit < (1 + aFoodQuantity))
			gFoodLimit = 1 + aFoodQuantity;

		// Disable food and weapon slots from the shop
		for (int aSlot : kUpgradeSlots)
		{
			theBoard->mSlotNumber[aSlot] = -1;
			theBoard->mSlotPrices[aSlot] = 0;
			theBoard->m0x374[aSlot] = -1;
			theBoard->mSlotUnlocked[aSlot] = false;
		}
	}
	else
	{
		// Boss tank (Tank 5) has no shop, grant weapon directly (aWeaponLevel + 4, capped at 12)
		if (theBoard->mTank == 5)
			theBoard->m0x3e4 = (std::min)(12, aWeaponLevel + 4);

		for (int aSlot : kUpgradeSlots)
		{
			if (aUpgradeAvailability == UPGRADE_AVAILABILITY_FREE_IN_SHOP && theBoard->mSlotNumber[aSlot] > -1)
				theBoard->mSlotPrices[aSlot] = 0;

			if (theBoard->mSlotUnlocked[aSlot])
				theBoard->MenuButtonSetupNoVT(aSlot, false);
		}
	}

	theBoard->mWidgetManager->MarkAllDirty();
}

void APGameController::ApplyStartingBonuses(Board* theBoard)
{
	UserProfile* aProfile = GetProfile();
	
	// give starting money 
	theBoard->mMoney += aProfile->mAPStartingMoneyBonus;
	theBoard->UpdateMoneyLabelText();
	
	// skip for cyrax level
	if (theBoard->mTank == 5) return;
	// Spawn bonus guppies
	for (int i = 0; i < aProfile->mAPStartingGuppies; i++) {
		auto aNewFish = theBoard->
			SpawnGuppy(mApp->mSeed->Next() % 520 + 20, mApp->mSeed->Next() % 265 + 105);
		aNewFish->mFoodAte = 2;
	}
}

void APGameController::ApplyLevelStart(Board* theBoard)
{
	// This function is called at the end of the board's own Init function. Changes made here
	// should apply to the level after all defaults have been loaded 
	UserProfile* aProfile = GetProfile();
	if (theBoard == NULL || aProfile == NULL || mApp->IsBonusLevel())
		return;

	mFishDeathsCounter = 0;

	// set trap cooldown to 60-180 seconds (1-3 minutes)
	mTrapCooldown = (rand() % 60 + 120) * 30;

	ApplyStartingBonuses(theBoard);
	ApplyUpgradeAvailabilities(theBoard);
	SetAlienExpect(theBoard);
}

bool APGameController::IsAlienRandomized() const
{
	return mBridge != NULL && mBridge->GetSlotData().mAlienRandomized;
}

void APGameController::SetAlienExpect(Board* theBoard)
{
	if (theBoard == NULL || mBridge == NULL)
		return;

	if (mApp != NULL && mApp->mGameMode == GAMEMODE_VIRTUAL_TANK)
		return;

	if (theBoard->IsFirstLevel())
	{
		theBoard->mAlienExpect = ALIEN_NONE;
		theBoard->mAlienExpect1 = ALIEN_NONE;
		theBoard->mAlienExpect2 = ALIEN_NONE;
		return;
	}

	const SlotData& aSlotData = mBridge->GetSlotData();
	if (!aSlotData.mAlienRandomized)
	{

		LevelConfig aCfg;
		LevelSettingsManager::GetDefaultConfig(LevelData(theBoard->mTank, theBoard->mLevel), mApp != NULL && mApp->mRelaxMode, aCfg);
		theBoard->mAlienExpect = aCfg.mAlienExpect;
		theBoard->mAlienExpect1 = aCfg.mAlienExpect;
		theBoard->mAlienExpect2 = ALIEN_NONE;
		if (theBoard->mAlienExpect != ALIEN_NONE && theBoard->mAlienTimer <= 0)
			theBoard->mAlienTimer = (aCfg.mAlienTimer > 0) ? aCfg.mAlienTimer : 2500;
		mLastAlien = theBoard->mAlienExpect;
		return;
	}
	// get alien list for this tank
	auto anIter = aSlotData.mAlienRandomization.find(theBoard->mTank);
	// guard if alien list is empty
	if (anIter == aSlotData.mAlienRandomization.end() || anIter->second.empty())
		return;

	const std::vector<int>& aAliens = anIter->second;

	// Pick first alien
	// roll through aliens until a different one from the last is picked
	// to help it feel 'more random'
	bool aHasDifferent = false;
	for (int aType : aAliens)
	{
		if (aType != mLastAlien)
		{
			aHasDifferent = true;
			break;
		}
	}
	int aChoice = aAliens[rand() % aAliens.size()];
	while (aHasDifferent && mLastAlien != ALIEN_NONE && mLastAlien == aChoice)
		aChoice = aAliens[rand() % aAliens.size()];
	int anAlien1 = aChoice;

	// Calculate chance for double spawn increasing with level in each tank
	const int aDoubleChances[] = { 0, 20, 30, 40, 60 };
	int aDoubleChance = aDoubleChances[theBoard->mLevel - 1];

	// Never roll for a second alien if Gus is the first alien
	bool aIsDoubleSpawn = (anAlien1 != ALIEN_GUS) && (aDoubleChance > 0) && ((rand() % 100) < aDoubleChance);

	if (aIsDoubleSpawn)
	{
		// Pick second alien (roll from all aliens and reroll until it's not Gus)
		int anAlien2 = aAliens[rand() % aAliens.size()];
		while (anAlien2 == ALIEN_GUS)
			anAlien2 = aAliens[rand() % aAliens.size()];

		theBoard->mAlienExpect = ALIEN_DOUBLE_SPAWN;
		theBoard->mAlienExpect1 = anAlien1;
		theBoard->mAlienExpect2 = anAlien2;
	}
	else
	{
		theBoard->mAlienExpect = anAlien1;
		theBoard->mAlienExpect1 = anAlien1;
		theBoard->mAlienExpect2 = ALIEN_NONE;
	}

	if (theBoard->mAlienExpect != ALIEN_NONE && theBoard->mAlienTimer <= 0)
		theBoard->mAlienTimer = 2500;
	mLastAlien = theBoard->mAlienExpect;
}

template<typename Func>
static void ForEachFishList(Board* theBoard, Func&& func)
{
	func(theBoard->mUltraList);
	func(theBoard->mOscarList);
	func(theBoard->mBreederList);
	func(theBoard->mGekkoList);
	func(theBoard->mPentaList);
	func(theBoard->mGrubberList);
	func(theBoard->mFishList);
}

void APGameController::UpdateBoard(Board* theBoard)
{
	if (theBoard == NULL)
		return;

	// Service notification queue: push notifications as long as the board's 3 notification slots have any room, waiting otherwise
	if (!mNotificationQueue.empty() && theBoard->HasNotificationRoom() && mNotificationCooldown == 0)
	{
		std::string aMsg = mNotificationQueue.front();
		mNotificationQueue.pop_front();

		// Show non-blocking green notification on board
		theBoard->ShowNotification(aMsg, false, -1);
		mNotificationCooldown += 30;
	}
	// Service traps during active gameplay (not during bonus rounds)
	UserProfile* aProf = GetProfile();
	if (aProf != NULL && !aProf->mAPQueuedTraps.empty() && !theBoard->mIsBonusRound && mTrapCooldown == 0)
	{
		mTrapCooldown = 300;

		APItem trap = aProf->mAPQueuedTraps.front();
		// Wait until active alien wave is defeated before triggering another wave
		if (trap == APItem::TRAP_ALIEN_ATTACK && (!theBoard->mAlienList->empty() || !theBoard->mBilaterusList->empty() || theBoard->mAlienTimer <= 300))
		{
			return;
		}

		aProf->mAPQueuedTraps.pop_front();
		mApp->SaveCurrentUserData();

		switch(trap)
		{
		case APItem::TRAP_ALIEN_ATTACK:
			SetAlienExpect(theBoard);
			if (theBoard->mAlienExpect == ALIEN_NONE)
			{
				theBoard->mAlienExpect = ALIEN_WEAK_SYLV;
				theBoard->mAlienExpect1 = ALIEN_WEAK_SYLV;
			}

			theBoard->mAlienTimer = 500;

			theBoard->ShowText("ALIEN ATTACK TRAP ACTIVATED!", true, -1);
			break;
		case APItem::TRAP_FAMINE:
		{
			// TODO: check that newHunger is the correct value. fish die at -500
			int newHunger = 50;
			theBoard->ShowText("FAMINE TRAP ACTIVATED!", true, -1);
			ForEachFishList(theBoard, [newHunger](auto* aList)
			{
				if (aList != NULL)
				{
					for (auto* aFish : *aList)
					{
						if (aFish != NULL)
							aFish->mHunger = newHunger;
					}
				}
			});
			break;
		}
		case APItem::TRAP_DEATH:
			// If fish are present in the tank, execute instant kill
			if (theBoard->HasAnyFish())
			{
				mSuppressDeathLink = true;
				ForEachFishList(theBoard, [](auto* aList)
				{
					if (aList != NULL)
					{
						auto aCopy = *aList;
						for (auto* aFish : aCopy)
						{
							if (aFish != NULL)
								aFish->Die(true);
						}
					}
				});
				mSuppressDeathLink = false;
			}
			break;
		case APItem::TRAP_KILL_ONE:
			if (theBoard->HasAnyFish())
			{
				mSuppressDeathLink = true;
				bool aKilledAny = false;
				ForEachFishList(theBoard, [&aKilledAny](auto* aList)
				{
					if (!aKilledAny && aList != NULL && !aList->empty())
					{
						auto aCopy = *aList;
						// pick a random element in the list
						int aRandom = rand() % aCopy.size();
						if (aCopy[aRandom] != NULL) {
							aCopy[aRandom]->Die(true);
							aKilledAny = true;
						}
					}
				});
				mSuppressDeathLink = false;
			}
			break;
		}
	}

	// Service Death Links during active gameplay
	if (!mPendingDeathLinks.empty() && !theBoard->mIsBonusRound) 
	{
		APDeathLink aDeathLink = mPendingDeathLinks.front();

		UserProfile* aProf = GetProfile();
		APItem aTrap;
		switch (mBridge->GetSlotData().mDeathLinkEffect) 
		{
		case (DEATH_LINK_EFFECT_RANDOM_TRAP):
			aTrap = (rand() % 2 == 0) ? APItem::TRAP_ALIEN_ATTACK : APItem::TRAP_FAMINE;
			break;
		case (DEATH_LINK_EFFECT_INSTANT_KILL):
			aTrap = APItem::TRAP_DEATH;
			break;
		case (DEATH_LINK_EFFECT_KILL_ONE_FISH):
			aTrap = APItem::TRAP_KILL_ONE;
			break;
		}
		
		mPendingDeathLinks.pop_front();
		aProf->mAPQueuedTraps.push_front(aTrap);
		mTrapCooldown = 100;
		std::string aMsg = aDeathLink.mCause.empty() ?
			("DEATH LINK: " + aDeathLink.mSource + " died!") :
			("DEATH LINK: " + aDeathLink.mCause);
		QueueNotification(aMsg);
	}
}


void APGameController::OnFishDied(const std::string& theCause)
{
	if (mBridge == NULL || !mBridge->GetSlotData().mDeathLink)
		return;

	if (mSuppressDeathLink)
		return;

	if (mApp->mBoard == NULL || mApp->mBoard->mIsBonusRound || mApp->mGameMode == GAMEMODE_VIRTUAL_TANK)
		return;

	mFishDeathsCounter++;
	int anAmnesty = mBridge->GetSlotData().mDeathLinkAmnesty;

	if (mFishDeathsCounter > anAmnesty)
	{
		std::string aCauseStr = mBridge->GetSlotName() + "'s " + theCause;
		mBridge->SendDeathLink(aCauseStr);
		mFishDeathsCounter = 0;

		QueueNotification("DEATH LINK SENT!");
	}
}

void APGameController::QueueNotification(const std::string& theMessage)
{
	if (theMessage.empty())
		return;

	mNotificationQueue.push_back(theMessage);
}

std::string APGameController::GetQueuedStatusString() const
{
	int aTrapCount = GetPendingTrapsCount();
	int aDeathLinkCount = (int)mPendingDeathLinks.size();

	if (aTrapCount == 0 && aDeathLinkCount == 0)
		return "";

	if (aTrapCount > 0 && aDeathLinkCount > 0)
		return StrFormat("Traps: %d  |  Death Links: %d", aTrapCount, aDeathLinkCount);
	else if (aTrapCount > 0)
		return StrFormat("%s Queued: %d", (aTrapCount == 1 ? "Trap" : "Traps"), aTrapCount);
	else
		return StrFormat("%s Queued: %d", (aDeathLinkCount == 1 ? "Death Link" : "Death Links"), aDeathLinkCount);
}
