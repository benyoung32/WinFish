#ifndef __PROFILEMGR_H__
#define __PROFILEMGR_H__

#include "SexyAppFramework/Common.h"
#include <set>
#include <deque>
#include "APDefinitions.h"

namespace Sexy
{
	class DataSync;

	class UserProfile
	{
	public:
		bool mUnlockedPets[24];
		int mNumOfUnlockedPets;
		int mTank;
		int mLevel;
		SexyString mUserName;
		int m0x40;
		int mId;
		int mShells;
		int m0x4c;
		int mCyraxNum;
		int mFinishedGameCount;
		bool m0x58;
		bool mFinishedGame;
		bool m0x5a[24];
		bool mUnlockedBackgrounds[6];
		bool m0x78[4];
		int m0x7c;
		int m0x80;
		uint mCheatCodeFlags;
		int m0x88;
		int m0x8c;
		int mBubbulatorBought;
		int mAlienAttractorBought;
		int m0x98;

		long long m0xa0;
		bool mStoreScreenBought[8];
		int mBonusItemId;
		int m0xb4;
		int mBonusLevelTickets;
		int mAdventureScores[21];
		int mTimeTrialScores[4];
		int mChallengeScores[4];

		// Archipelago connection for this profile; an empty slot means the profile isn't an AP profile.
		std::string mAPServer;
		std::string mAPSlot;
		std::string mAPPassword;
		std::string mAPSlotData;

		// Received-item tracking. It is saved with the rest of the profile at the game's normal save points,
		// so it always matches the item effects in the save. Checked locations aren't stored: the server has them.
		std::string mAPSeed;		// seed the index belongs to; a different seed resets it
		int mAPItemIndex;			// received items already applied
		// Checks made in game that the server hasn't confirmed yet (e.g. a level cleared while disconnected,
		// which can't be replayed). Resent on connect; entries leave once the server reports them checked.
		std::set<APLocation> mAPPendingChecks;

		int mAPFoodQuality;
		int mAPFoodQuantity;
		int mAPPetSlots;
		int mAPWeaponLevel;
		int mAPStartingMoneyBonus;
		int mAPStartingGuppies;
		bool mAPUnlockedTanks[4];
		int mAPTankLevels[4];
		int mAPUpgradeAvailability;
		bool mSeenTutorial;
		std::deque<APItem> mAPQueuedTraps;

	public:
		UserProfile();

		void						LoadFromMemory();
		void						Init();
		void						SetCheatFlag(char thePos, bool theFlag);
		bool						ToggleCheatFlag(char theIdx);
		void						SyncUsersDat(DataSync& theDataSync);
		void						Save();
		void						SyncData(DataSync& theDataSync);
		void						UnlockPet(int thePetId, bool unlock);
		void						AddShells(int theValue);
		bool						IsPetUnlocked(int idx);
		void						NextLevel();
		SexyString					GetSaveGameFilePath(int theGameMode, int theUserId, int theTank = 0);
		void						DeleteUserAppData();
		void						SaveScreenSaver(int unk);
		void						Unk01();
		void						WriteAdventureScore(int theTank, int theLevel, int theScore);
		void						WriteTimeTrialScore(int theTank, int theScore);
		void						WriteChallengeScore(int theTank, int theScore);
		int							ReadScreenSaverData(bool doErase);
		void						UpdateStoreData(long long theNewTime);
		int							GetAdventureScore(int theTank, int theLevel);
		int							GetTimeTrialScore(int theTank);
		int							GetChallengeScore(int theTank);

		bool						HasAPConnection() const { return !mAPServer.empty() && mAPServer != "archipelago.gg:" && !mAPSlot.empty(); }

		static SexyString			MakeAPProfileKey(const std::string& theSlot, const std::string& theServer);
		SexyString					GetDisplayName() const;
	};

	typedef std::map<SexyString, UserProfile> UserProfilesMap;

	class ProfileMgr
	{
	public:
		UserProfilesMap*			mProfilesMap; // map has m0x160 and m0x161 flags
		int							mCurrentUserId;
		int							m0x10;
		int							m0x14;

	public:
		ProfileMgr();
		~ProfileMgr();

		UserProfile*				GetUserProfile(const SexyString& theProfileName);
		UserProfile*				GetFirstUserProfile();
		UserProfile*				GetFirstAPProfile();
		void						SyncUsersDat(DataSync& theDataSync);
		void						ReadUsersDat();
		void						SaveUsersDat();
		UserProfile*				InsertProfile(UserProfile* theProfile);
		UserProfile*				MakeNewUser(SexyString* theUserName);
		bool						RenameUser(SexyString& theOldUserName, SexyString& theNewUserName);
		bool						DeleteUser(SexyString& theUserName);
		void						CapMaxUserCount();
	};
}

#endif