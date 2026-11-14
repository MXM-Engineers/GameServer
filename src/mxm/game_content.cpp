#include <common/utils.h>
#include <EAStdC/EAString.h>
#include <EAStdC/EASprintf.h>
#include <tinyxml2.h>
#include <math.h>

#include "core.h"
#include "game_content.h"

using namespace tinyxml2;
constexpr eastl::hash<const char*> strHash;

static GameXmlContent* g_GameXmlContent = nullptr;

static Path gameDataDir = L"gamedata";

bool GameXmlContent::LoadMasterDefinitions()
{
	// Parse CREATURE_CHARACTER.xml once
	if(!LoadXMLFile(L"/CREATURE_CHARACTER.xml", xmlCREATURECHARACTER)) return false;

	// get master IDs
	for(XMLElement* pNodeMaster = xmlCREATURECHARACTER.FirstChildElement()->FirstChildElement();
		pNodeMaster;
		pNodeMaster = pNodeMaster->NextSiblingElement()) {
		masters.push_back();
		Master& master = masters.back();

		i32 masterID;
		pNodeMaster->QueryAttribute("ID", &masterID);

		const char* className;
		XMLElement* pStatsCompData = pNodeMaster->FirstChildElement("StatsComData");
		pStatsCompData->QueryStringAttribute("_class", &className);

		// read skill ids
		XMLElement* pSkillElt = pNodeMaster->FirstChildElement("SkillComData")->FirstChildElement();
		do {
			i32 skillID;
			pSkillElt->QueryAttribute("_Index", &skillID);
			master.skillIDs.push_back((SkillID)skillID);
			const char* skillSlot = pSkillElt->Attribute("_SkillSlot");
			ASSERT(skillSlot);
			if(strcmp(skillSlot, "SKILL_SLOT_SHIRK") == 0) {
				ASSERT(master.shirkSkillID == SkillID::INVALID);
				master.shirkSkillID = (SkillID)skillID;
			}
			const char* unlock = pSkillElt->Attribute("_UnLock");
			u8 unlocked = 1;
			if(unlock && (unlock[0] == 'F' || unlock[0] == 'f')) unlocked = 0;
			master.skillUnlocked.push_back(unlocked);
			pSkillElt = pSkillElt->NextSiblingElement();
		} while(pSkillElt);
		ASSERT(master.shirkSkillID != SkillID::INVALID);

		XMLElement* pEquip = pNodeMaster->FirstChildElement("EquipComData");
		if(pEquip) {
			for(XMLElement* pDef = pEquip->FirstChildElement("_DefaultWeaponIndex"); pDef; pDef = pDef->NextSiblingElement("_DefaultWeaponIndex")) {
				i32 wid = 0;
				if(pDef->QueryIntAttribute("DATA", &wid) == XML_SUCCESS && master.defaultWeaponIDs.size() < master.defaultWeaponIDs.capacity()) {
					master.defaultWeaponIDs.push_back((WeaponIndex)wid);
				}
			}
			for(XMLElement* pFair = pEquip->FirstChildElement("_FairPvPWeaponIndex"); pFair; pFair = pFair->NextSiblingElement("_FairPvPWeaponIndex")) {
				i32 wid = 0;
				if(pFair->QueryIntAttribute("DATA", &wid) == XML_SUCCESS && master.fairPvpWeaponIDs.size() < master.fairPvpWeaponIDs.capacity()) {
					master.fairPvpWeaponIDs.push_back((WeaponIndex)wid);
				}
			}
		}

		// save master data
		master.ID = (CreatureIndex)masterID;
		master.classType = (ClassType)(masterID - 100000000);
		master.className = className;
		masterClassStringMap.emplace(strHash(master.className.data()), &master);
		DBG_ASSERT(masterClassStringMap.find(strHash("CLASS_TYPE_STRIKER")) != masterClassStringMap.end());

		masterClassTypeMap.emplace(master.classType, &master);
		masterIdMap.emplace(master.ID, &master);

	}

	return true;
}

bool GameXmlContent::LoadJumpMotion()
{
	XMLDocument doc;
	if(!LoadXMLFile(L"/JumpMotion.xml", doc)) return false;
	XMLElement* root = doc.FirstChildElement("JumpMotion");
	if(!root || root->QueryFloatAttribute("creatureGravity", &creatureGravity) != XML_SUCCESS ||
		!std::isfinite(creatureGravity) || creatureGravity >= 0) {
		LOG("ERROR(LoadJumpMotion): invalid creatureGravity");
		return false;
	}

	constexpr const char* directions[] = { "Stand", "Front", "Left", "Right", "Back" };
	STATIC_ASSERT(ARRAY_COUNT(directions) == (size_t)JumpDirection::Count);
	for(XMLElement* profile = root->FirstChildElement(); profile; profile = profile->NextSiblingElement()) {
		const char* className = profile->Attribute("class");
		const char* directionName = profile->Attribute("direction");
		const char* source = profile->Attribute("source");
		i32 animation = 0;
		if(strcmp(profile->Name(), "Profile") != 0 || !className || !directionName || !source || !*source ||
			profile->QueryIntAttribute("animation", &animation) != XML_SUCCESS || animation <= 0) {
			LOG("ERROR(LoadJumpMotion): invalid profile metadata");
			return false;
		}
		auto found = masterClassStringMap.find(strHash(className));
		if(found == masterClassStringMap.end() || found->second->className != className) {
			LOG("ERROR(LoadJumpMotion): unknown class %s", className);
			return false;
		}
		size_t direction = 0;
		while(direction < ARRAY_COUNT(directions) && strcmp(directionName, directions[direction]) != 0) ++direction;
		if(direction == ARRAY_COUNT(directions)) {
			LOG("ERROR(LoadJumpMotion): unknown direction %s", directionName);
			return false;
		}
		JumpMotion& motion = found->second->jumpMotions[direction];
		if(motion.duration != 0) {
			LOG("ERROR(LoadJumpMotion): duplicate profile %s %s", className, directionName);
			return false;
		}
		if(profile->QueryFloatAttribute("duration", &motion.duration) != XML_SUCCESS ||
			!std::isfinite(motion.duration) || motion.duration <= 0) {
			LOG("ERROR(LoadJumpMotion): invalid duration %s %s", className, directionName);
			return false;
		}
		for(size_t i = 0; i < motion.heights.size(); ++i) {
			char field[8];
			EA::StdC::Sprintf(field, "V_Y%u", (u32)i);
			if(profile->QueryFloatAttribute(field, &motion.heights[i]) != XML_SUCCESS || !std::isfinite(motion.heights[i])) {
				LOG("ERROR(LoadJumpMotion): invalid %s for %s %s", field, className, directionName);
				return false;
			}
		}
	}
	for(const Master& master: masters) {
		for(size_t direction = 0; direction < ARRAY_COUNT(directions); ++direction) {
			if(master.jumpMotions[direction].duration <= 0) {
				LOG("ERROR(LoadJumpMotion): missing profile %s %s", master.className.c_str(), directions[direction]);
				return false;
			}
			ASSERT(master.jumpMotions[direction].duration > 0);
		}
	}
	return true;
}

static HorizontalMoveType HorizontalMoveTypeFromString(const char* name)
{
	if(!name || !*name) return HorizontalMoveType::Any;
	if(strcmp(name, "STAND") == 0) return HorizontalMoveType::Stand;
	if(strcmp(name, "FRONT") == 0) return HorizontalMoveType::Front;
	if(strcmp(name, "LEFT") == 0) return HorizontalMoveType::Left;
	if(strcmp(name, "RIGHT") == 0) return HorizontalMoveType::Right;
	if(strcmp(name, "BACK") == 0) return HorizontalMoveType::Back;
	return HorizontalMoveType::Any;
}

static bool LoadHorizontalMotionVariant(XMLElement* branch, HorizontalMotionVariant& variant, const char* className, const char* actionName)
{
	i32 sampleCount = 0;
	i32 randomCaseValue = 0;
	if(strcmp(branch->Name(), "Branch") != 0 ||
		branch->QueryIntAttribute("sampleCount", &sampleCount) != XML_SUCCESS ||
		sampleCount < 1 || sampleCount > (i32)HorizontalMotionVariant::MaxSamples) {
		LOG("ERROR(LoadHorizontalMotion): invalid branch metadata %s %s", className, actionName);
		return false;
	}
	const char* moveTypeName = branch->Attribute("moveType");
	if(moveTypeName && !*moveTypeName) {
		LOG("ERROR(LoadHorizontalMotion): empty moveType %s %s", className, actionName);
		return false;
	}
	if(moveTypeName && strcmp(moveTypeName, "STAND") != 0 && strcmp(moveTypeName, "FRONT") != 0 &&
		strcmp(moveTypeName, "LEFT") != 0 && strcmp(moveTypeName, "RIGHT") != 0 &&
		strcmp(moveTypeName, "BACK") != 0) {
		LOG("ERROR(LoadHorizontalMotion): unknown moveType %s for %s %s", moveTypeName, className, actionName);
		return false;
	}
	variant.moveType = HorizontalMoveTypeFromString(moveTypeName);
	if(branch->Attribute("randomCaseValue")) {
		if(branch->QueryIntAttribute("randomCaseValue", &randomCaseValue) != XML_SUCCESS ||
			randomCaseValue < 0 || randomCaseValue > 65535) {
			LOG("ERROR(LoadHorizontalMotion): invalid randomCaseValue %s %s", className, actionName);
			return false;
		}
		variant.hasRandom = true;
		variant.randomCaseValue = (u16)randomCaseValue;
	}
	if(branch->QueryFloatAttribute("HorizonRotate", &variant.horizonRotate) != XML_SUCCESS ||
		!std::isfinite(variant.horizonRotate)) {
		LOG("ERROR(LoadHorizontalMotion): invalid HorizonRotate %s %s", className, actionName);
		return false;
	}
	if(branch->QueryFloatAttribute("duration", &variant.duration) != XML_SUCCESS ||
		!std::isfinite(variant.duration) || variant.duration <= 0) {
		LOG("ERROR(LoadHorizontalMotion): invalid branch duration %s %s", className, actionName);
		return false;
	}
	variant.sampleCount = (u8)sampleCount;
	for(i32 i = 0; i < sampleCount; ++i) {
		char field[8];
		EA::StdC::Sprintf(field, "H_Y%u", (u32)i);
		if(branch->QueryFloatAttribute(field, &variant.samples[i]) != XML_SUCCESS || !std::isfinite(variant.samples[i])) {
			LOG("ERROR(LoadHorizontalMotion): invalid %s for %s %s", field, className, actionName);
			return false;
		}
	}
	return true;
}

bool GameXmlContent::LoadHorizontalMotion()
{
	XMLDocument doc;
	if(!LoadXMLFile(L"/HorizontalMotion.xml", doc)) return false;
	XMLElement* root = doc.FirstChildElement("HorizontalMotion");
	if(!root) {
		LOG("ERROR(LoadHorizontalMotion): missing HorizontalMotion root");
		return false;
	}

	for(XMLElement* profile = root->FirstChildElement(); profile; profile = profile->NextSiblingElement()) {
		const char* className = profile->Attribute("class");
		const char* actionName = profile->Attribute("action");
		const char* source = profile->Attribute("source");
		i32 animation = 0;
		if(strcmp(profile->Name(), "Profile") != 0 || !className || !actionName || !source || !*source ||
			EA::StdC::Strncmp(className, "CLASS_TYPE_", 11) != 0 ||
			profile->QueryIntAttribute("animation", &animation) != XML_SUCCESS || animation <= 0) {
			LOG("ERROR(LoadHorizontalMotion): invalid profile metadata");
			return false;
		}
		const ClassType classType = ClassTypeFromString(className + 11);
		if(classType == ClassType::NONE) {
			LOG("ERROR(LoadHorizontalMotion): unknown class %s", className);
			return false;
		}
		const ActionStateID actionID = ActionStateFromString(actionName);
		if(actionID == ActionStateID::INVALID) {
			LOG("ERROR(LoadHorizontalMotion): unknown action %s", actionName);
			return false;
		}
		auto found = actionListMap.find(classType);
		if(found == actionListMap.end()) {
			LOG("ERROR(LoadHorizontalMotion): no actions for %s", className);
			return false;
		}
		bool foundAction = false;
		foreach(it, found->second) {
			if(it->ID != actionID) continue;
			HorizontalMotion& motion = it->horizontalMotion;
			if(motion.variantCount != 0) {
				LOG("ERROR(LoadHorizontalMotion): duplicate profile %s %s", className, actionName);
				return false;
			}
			for(XMLElement* branch = profile->FirstChildElement("Branch"); branch; branch = branch->NextSiblingElement("Branch")) {
				if(motion.variantCount >= HorizontalMotion::MaxVariants) {
					LOG("ERROR(LoadHorizontalMotion): too many branches %s %s", className, actionName);
					return false;
				}
				if(!LoadHorizontalMotionVariant(branch, motion.variants[motion.variantCount], className, actionName)) {
					return false;
				}
				++motion.variantCount;
			}
			if(motion.variantCount < 1) {
				LOG("ERROR(LoadHorizontalMotion): missing branches %s %s", className, actionName);
				return false;
			}
			foundAction = true;
			break;
		}
		if(!foundAction) {
			LOG("ERROR(LoadHorizontalMotion): unknown action %s %s", className, actionName);
			return false;
		}
	}

	foreach(master, masters) {
		foreach(skillID, master->skillIDs) {
			auto skillFound = skillMap.find(*skillID);
			if(skillFound == skillMap.end()) continue;
			const ActionStateID actionID = skillFound->second.action;
			if(actionID == ActionStateID::INVALID) continue;
			auto list = actionListMap.find(master->classType);
			if(list == actionListMap.end()) continue;
			foreach(action, list->second) {
				if(action->ID != actionID) continue;
				bool required = false;
				foreach(cmd, action->commands) {
					if(cmd->type == ActionCommand::Type::GRAPH_MOVE_HORZ) {
						required = true;
						break;
					}
				}
				if(required && action->horizontalMotion.variantCount == 0) {
					LOG("ERROR(LoadHorizontalMotion): missing profile %s %s", master->className.c_str(), ActionStateToString(action->ID));
					return false;
				}
				for(u8 i = 0; i < action->horizontalMotion.variantCount; ++i) {
					ASSERT(action->horizontalMotion.variants[i].duration > 0);
					ASSERT(action->horizontalMotion.variants[i].sampleCount >= 1);
				}
			}
		}
	}
	return true;
}

bool GameXmlContent::LoadCharacterBaseStats()
{
	XMLDocument doc;
	if(!LoadXMLFile(L"/CHARACTER_BASE_STATS.xml", doc)) return false;

	XMLElement* root = doc.FirstChildElement();
	ASSERT(root);
	for(XMLElement* info = root->FirstChildElement(); info; info = info->NextSiblingElement()) {
		i32 id = 0;
		if(info->QueryAttribute("ID", &id) != XML_SUCCESS) continue;
		auto found = masterIdMap.find((CreatureIndex)id);
		if(found == masterIdMap.end()) {
			WARN("CHARACTER_BASE_STATS unknown master %d", id);
			continue;
		}
		Master& master = *found->second;

		for(XMLElement* st = info->FirstChildElement("STAT"); st; st = st->NextSiblingElement("STAT")) {
			i32 type = 0;
			f32 value = 0.f;
			st->QueryAttribute("type", &type);
			st->QueryAttribute("value", &value);
			ASSERT(master.baseStats.size() < master.baseStats.capacity());
			master.baseStats.push_back({ (u8)type, value });

		}
	}

	foreach(it, masters) {
		ASSERT(!it->baseStats.empty());
	}
	return true;
}


bool GameXmlContent::LoadMasterSkinsDefinitions()
{
	XMLDocument doc;
	if(!LoadXMLFile(L"/CHARACTERSKIN.xml", doc)) return false;

	XMLElement* pSkinElt = doc.FirstChildElement()->FirstChildElement()->FirstChildElement();
	do {
		i32 skinIndex;
		pSkinElt->QueryAttribute("_SkinIndex", &skinIndex);

		const char* classType;
		pSkinElt->QueryStringAttribute("_ClassType", &classType);

		auto found = masterClassStringMap.find(strHash(classType));
		if(found == masterClassStringMap.end()) {
			WARN("class '%s' not found in masterClassMap, ignored", classType);
		}
		else {
			Master& master = *found->second;
			master.skinIDs.push_back((SkinIndex)skinIndex);
		}

		pSkinElt = pSkinElt->NextSiblingElement();
	} while(pSkinElt);

	return true;
}

bool GameXmlContent::LoadMasterWeaponDefinitions()
{
	// Parse WEAPON.xml once
	if(!LoadXMLFile(L"/WEAPON.xml", xmlWEAPON)) return false;

	XMLElement* pWeapElt = xmlWEAPON.FirstChildElement()->FirstChildElement();
	do {
		i32 ID;
		pWeapElt->QueryAttribute("ID", &ID);

		XMLElement* pItemComData = pWeapElt->FirstChildElement("ItemComData");

		const char* classType;
		pItemComData->QueryStringAttribute("_RequireClass", &classType);

		auto found = masterClassStringMap.find(strHash(classType));
		if(found == masterClassStringMap.end()) {
			WARN("class '%s' not found in masterClassMap, ignored", classType);
		}
		else {
			Master& master = *found->second;
			master.weaponIDs.push_back((WeaponIndex)ID);
		}

		pWeapElt = pWeapElt->NextSiblingElement();
	} while(pWeapElt);

	if(!LoadWeaponModelDefinitions()) {
		LOG("ERROR(LoadWeaponModelDefinitions): failed");
		return false;
	}

	return true;
}

bool GameXmlContent::LoadXMLFile(const wchar* fileName, tinyxml2::XMLDocument& xmlData)
{
	// Find a better way to check this
	// Simple path hash map?
	ASSERT_MSG(xmlData.NoChildren(), "xml already parsed");

	Path filePath = gameDataDir;
	PathAppend(filePath, fileName);

	i32 fileSize;
	u8* fileData = FileOpenAndReadAll(filePath.data(), &fileSize);
	if (!fileData) {
		LOG("ERROR(LoadXMLFile): failed to open '%ls'", filePath.data());
		return false;
	}
	defer(memFree(fileData));

	XMLError error = xmlData.Parse((char*)fileData, fileSize);
	if (error != XML_SUCCESS) {
		LOG("ERROR(LoadXMLFile): error parsing '%ls' > '%s'", filePath.data(), xmlData.ErrorStr());
		return false;
	}

	return true;
}

// FIXME: merge with LoadMasterDefinitions
bool GameXmlContent::LoadMasterDefinitionsModel()
{
	// Parse SKILLS.xml once
	if(!LoadXMLFile(L"/SKILL.xml", xmlSKILL)) return false;

	// Parse SKILL_PROPERTY.xml once
	if(!LoadXMLFile(L"/SKILL_PROPERTY.xml", xmlSKILLPROPERTY)) return false;

	LoadAllSkills(); // TODO: move

	// get master IDs
	XMLElement* pNodeMaster = xmlCREATURECHARACTER.FirstChildElement()->FirstChildElement();
	do {
		i32 masterID;
		pNodeMaster->QueryAttribute("ID", &masterID);

		auto found = masterClassTypeMap.find((ClassType)(masterID - 100000000));
		ASSERT(found != masterClassTypeMap.end());
		auto& master = found->second;

		CharacterModel &character = master->character;

		// Entity data
		XMLElement* pEntityComData = pNodeMaster->FirstChildElement("EntityComData");
		const char* entityTypeTemp;
		pEntityComData->QueryStringAttribute("_Type", &entityTypeTemp);

		// Creature data
		float moveSpeed;
		float rotateSpeed;
		float scale;

		pEntityComData->QueryFloatAttribute("_MoveSpeed", &moveSpeed);
		pEntityComData->QueryFloatAttribute("_RotateSpeed", &rotateSpeed);
		pEntityComData->QueryFloatAttribute("_Scale", &scale);

		
		XMLElement* pCreatureCompData = pNodeMaster->FirstChildElement("CreatureComData");

		const char* creatureTypeTemp;
		pCreatureCompData->QueryStringAttribute("_Type", &creatureTypeTemp);

		XMLElement* pMoveControllerComData = pNodeMaster->FirstChildElement("MoveController_ComData");

		i32 actorRadius, actorHeight;
		pMoveControllerComData->QueryIntAttribute("ActorRadius", &actorRadius);
		pMoveControllerComData->QueryIntAttribute("ActorHeight", &actorHeight);

		XMLElement* pPhysxMeshComData = pNodeMaster->FirstChildElement("PhysXMeshComData");

		i32 colliderRadius, colliderHeight;
		pPhysxMeshComData->QueryIntAttribute("_ColliderRadius", &colliderRadius);
		pPhysxMeshComData->QueryIntAttribute("_ColliderHeight", &colliderHeight);

		XMLElement* pStatsCompData = pNodeMaster->FirstChildElement("StatsComData");

		// Read character data: skills

		// read skill ids
		SkillsModel& _skillsModel = *character.getSkills();
		XMLElement* pSkillElt = pNodeMaster->FirstChildElement("SkillComData")->FirstChildElement();
		do {
			i32 skillID;
			const char* skillSlot;
			
			pSkillElt->QueryAttribute("_Index", &skillID);
			pSkillElt->QueryStringAttribute("_SkillSlot", &skillSlot);
			VERBOSE("SkillID: %d", skillID);

			//Yes this could be done in a shorter way perhaps but atleast it's not as dangerous as previous code.
			int slotIndex = GetSkillSlotIndex(skillSlot);
			if (slotIndex >= 0 && slotIndex < 4) {
				LoadMasterSkillWithID(*_skillsModel.getSkillByIndex(slotIndex), skillID);
			}
			else if (slotIndex == -2) {
				LoadMasterSkillWithID(*_skillsModel.getUltimate(), skillID);
			}
			else if (slotIndex >= -6 && slotIndex <= -3) {
				// Handle other slot types or leave empty for now
				VERBOSE("Skill slot '%s' recognized but not implemented", skillSlot);
			}
			else {
				LOG("UNSUPPORTED skillslot: %s\n", skillSlot);
			}

			pSkillElt = pSkillElt->NextSiblingElement();
		} while (pSkillElt);

		// save master data
		character.setID(masterID);
		// entity data
		character.setEntityType(StringToEntityType(entityTypeTemp));
		// creature data
		character.setCreatureType(StringToCreatureType(creatureTypeTemp));
		character.setMoveSpeed(moveSpeed);
		character.setRotateSpeed(rotateSpeed);
		character.setScale(scale);
		//MoveController data
		character.setActorHeight(actorHeight);
		character.setActorRadius(actorRadius);
		//Physx data
		character.setColliderHeight(colliderHeight);
		character.setColliderRadius(colliderRadius);
		
		pNodeMaster = pNodeMaster->NextSiblingElement();

		//LOG("DEBUG MASTER: Creature Type %d, ID %d, movement speed %f, normal movement speed %f, skill 1 ID %d", character.getCreatureType(), 
		//	character.getID(), character.getMoveSpeed(), character.getNormalMoveSpeed(), character.getSkills()->getSkillByIndex(0)->getID());
		character.Print();
	} while (pNodeMaster);

	return true;
}

void GameXmlContent::LoadAllSkills()
{
	XMLElement* pNodeSkill = xmlSKILL.FirstChildElement()->FirstChildElement();

	static const eastl::hash_map<eastl::string, SkillType> skillTypeMap = {
		{"SKILL_TYPE_PASSIVE", SkillType::PASSIVE},
		{"SKILL_TYPE_NORMAL", SkillType::NORMAL},
		{"SKILL_TYPE_TOGGLE", SkillType::TOGGLE},
		{"SKILL_TYPE_SUMMON", SkillType::SUMMON},
		{"SKILL_TYPE_STANCE", SkillType::STANCE},
		{"SKILL_TYPE_SHIRK", SkillType::SHIRK},
		{"SKILL_TYPE_COMBO", SkillType::COMBO},
		{"SKILL_TYPE_BREAKFALL", SkillType::BREAKFALL},
	};

	do {
		SkillNormalModel skill;

		i32 skillID;
		pNodeSkill->QueryAttribute("ID", &skillID);
		skill.setID(skillID);

		XMLElement* pNodeCommonSkill = pNodeSkill->FirstChildElement("ST_COMMONSKILL");

		// parse type
		const char* typeStr;
		pNodeCommonSkill->QueryStringAttribute("_Type", &typeStr);

		auto it = skillTypeMap.find(typeStr);
		SkillType type = (it != skillTypeMap.end()) ? it->second : SkillType::INVALID;

		skill.type = type;

		// parse action
		const char* actionStr = 0;
		pNodeCommonSkill->QueryStringAttribute("_Action", &actionStr);
		if(actionStr) {
			skill.action = ActionStateFromString(actionStr);
		}

		for(int i = 0; i < 6; i++) {
			SkillNormalLevelModel& _skillNormalLevelModel = *skill.getSkillNormalLevelByIndex(i);
			SetValuesSkillNormalLevel(*pNodeCommonSkill, _skillNormalLevelModel);
		}

		// TODO: slow
		LoadMasterSkillPropertyWithID(skill, skillID);

		skillMap.emplace(SkillID(skillID), skill);

		pNodeSkill = pNodeSkill->NextSiblingElement();
	} while (pNodeSkill);
}

bool GameXmlContent::LoadMasterSkillWithID(SkillNormalModel& SkillNormal, i32 skillID)
{
	XMLElement* pNodeSkill = xmlSKILL.FirstChildElement()->FirstChildElement();

	do {
		i32 _skillID;
		pNodeSkill->QueryAttribute("ID", &_skillID);
		if (_skillID == skillID)
		{
			XMLElement* pNodeCommonSkill = pNodeSkill->FirstChildElement("ST_COMMONSKILL");
			VERBOSE("Skill Match");
			const char* SkillTypeTemp;
			pNodeCommonSkill->QueryStringAttribute("_Type", &SkillTypeTemp);
			{
				SkillNormal.setID(_skillID);

				for (int i = 0; i < 6; i++)
				{
					SkillNormalLevelModel& _skillNormalLevelModel = *SkillNormal.getSkillNormalLevelByIndex(i);
					SetValuesSkillNormalLevel(*pNodeCommonSkill, _skillNormalLevelModel);
				}

				LoadMasterSkillPropertyWithID(SkillNormal, _skillID);
			}
			break;
		}

		pNodeSkill = pNodeSkill->NextSiblingElement();
	} while (pNodeSkill);
	
	return true;
}

bool GameXmlContent::LoadMasterSkillPropertyWithID(SkillNormalModel& SkillNormal, i32 skillID)
{
	XMLElement* pNodeInfo = xmlSKILLPROPERTY.FirstChildElement()->FirstChildElement();

	do {
		i32 _skillID;
		XMLElement * pNodeSkillProperty = pNodeInfo->FirstChildElement("ST_SKILL_PROPERTY");
		pNodeSkillProperty->QueryAttribute("_SkillIndex", &_skillID);

		if (_skillID == skillID)
		{
			int level = 0;
			float _temp = 0.0f;

			//Probably add check to see if this attribute exist which it should
			pNodeSkillProperty->QueryIntAttribute("_Priority", &level);

			//LOG("Skill Match");
			XMLElement* pNodePropertyLevel = pNodeSkillProperty->FirstChildElement("_PROPERTY_LEVEL");
			if(pNodePropertyLevel) { // some skills don't have a level property (180000010 for example)
				//Need -1 to correct index
				for (int i = level-1; i < 6; i++)
				{
					SkillNormalLevelModel& _skillNormalLevelModel = *SkillNormal.getSkillNormalLevelByIndex(i);
					_skillNormalLevelModel.setLevel(level);
					SetValuesSkillNormalLevel(*pNodePropertyLevel, _skillNormalLevelModel);
				}
			}
		}
	
		pNodeInfo = pNodeInfo->NextSiblingElement();
	} while (pNodeInfo);

	return true;
}

bool GameXmlContent::LoadWeaponModelDefinitions()
{
	//get weapon IDS
	XMLElement* pNodeWeapon = xmlWEAPON.FirstChildElement()->FirstChildElement();
	do {
		//weaponModel.push_back();
		//WeaponModel& weapon = weaponModel.back();

		i32 weaponID;
		pNodeWeapon->QueryAttribute("ID", &weaponID);

		// WeaponComData
		XMLElement* pWeaponComData = pNodeWeapon->FirstChildElement("WeaponComData");
		float attack, pvpattack;
		
		pWeaponComData->QueryFloatAttribute("_Attack", &attack);
		pWeaponComData->QueryFloatAttribute("_PvPAttack", &pvpattack);

		// save weapon data
		//weapon.setAttack(attack);

		pNodeWeapon = pNodeWeapon->NextSiblingElement();
	} while (pNodeWeapon);

	return true;
}

void GameXmlContent::SetValuesSkillNormalLevel(XMLElement& pNodeCommonSkill, SkillNormalLevelModel& _skillNormalLevelModel)
{
	f32 _temp;
	i64 ival;

	if (pNodeCommonSkill.QueryFloatAttribute("_AddGroggy", &_temp) == XML_SUCCESS)
	{
		_skillNormalLevelModel.setAddGroggy(_temp);
	}
	if (pNodeCommonSkill.QueryFloatAttribute("_AttackMultiplier", &_temp) == XML_SUCCESS)
	{
		_skillNormalLevelModel.setAttackMultiplier(_temp);
	}
	if (pNodeCommonSkill.QueryFloatAttribute("_BaseDamage", &_temp) == XML_SUCCESS)
	{
		_skillNormalLevelModel.setBaseDamage(_temp);
	}
	if (pNodeCommonSkill.QueryFloatAttribute("_ConsumeEP", &_temp) == XML_SUCCESS)
	{
		_skillNormalLevelModel.setConsumeEP(_temp);
	}
	if (pNodeCommonSkill.QueryFloatAttribute("_ConsumeMP", &_temp) == XML_SUCCESS)
	{
		_skillNormalLevelModel.setConsumeMP(_temp);
	}
	if (pNodeCommonSkill.QueryFloatAttribute("_ConsumeUG", &_temp) == XML_SUCCESS)
	{
		_skillNormalLevelModel.setConsumeUG(_temp);
	}
	if (pNodeCommonSkill.QueryFloatAttribute("_CoolTime", &_temp) == XML_SUCCESS)
	{
		_skillNormalLevelModel.setCoolTime(_temp);
	}
	if (pNodeCommonSkill.QueryInt64Attribute("_SkillIndex", &ival) == XML_SUCCESS)
	{
		_skillNormalLevelModel.setSkillIndex(ival);
	}
	if (pNodeCommonSkill.QueryFloatAttribute("_SkillRangeLengthX", &_temp) == XML_SUCCESS)
	{
		_skillNormalLevelModel.setSkillRangeLengthX(_temp);
	}
	if (pNodeCommonSkill.QueryFloatAttribute("_SkillRangeLengthY", &_temp) == XML_SUCCESS)
	{
		_skillNormalLevelModel.setSkillRangeLengthY(_temp);
	}
	if (pNodeCommonSkill.QueryFloatAttribute("_TargetMaxDistance", &_temp) == XML_SUCCESS)
	{
		_skillNormalLevelModel.setTargetMaxDistance(_temp);
	}
	if (pNodeCommonSkill.QueryFloatAttribute("_TargetRangeLengthX", &_temp) == XML_SUCCESS)
	{
		_skillNormalLevelModel.setTargetRangeLengthX(_temp);
	}
	if (pNodeCommonSkill.QueryFloatAttribute("_TargetRangeLengthY", &_temp) == XML_SUCCESS)
	{
		_skillNormalLevelModel.setTargetRangeLengthY(_temp);
	}
}

//Todo make this loop and finish it
void GameXmlContent::SetWeaponSpecRef(XMLElement& pNodeWeaponSpecRef, WeaponSpec& _weaponSpec)
{
	// Define a function pointer type for WeaponSpec setter methods
	using SetterFunction = void (WeaponSpec::*)(float);

	// Create a lookup table mapping weapon spec references to setter functions
	static const eastl::hash_map<eastl::string, SetterFunction> weaponSpecSetters = {
		{"WEAPONSPEC_REF_FIRINGMETHOD_CHARGING_TIME_LEVEL1", &WeaponSpec::setFiringMethodChargingTimeLevel1},
		{"WEAPONSPEC_REF_FIRINGMETHOD_CHARGING_TIME_LEVEL2", &WeaponSpec::setFiringMethodChargingTimeLevel2},
		{"WEAPONSPEC_REF_FIRINGMETHOD_CHARGING_TIME_LEVEL3", &WeaponSpec::setFiringMethodChargingTimeLevel3},
		{"WEAPONSPEC_REF_FIRINGMETHOD_COMBO_FIREDELAY", &WeaponSpec::setFiringMethodComboFireDelay},
		{"WEAPONSPEC_REF_FIRINGMETHOD_COMBO_VALIDTIME", &WeaponSpec::setFiringMethodComboValidTime},
		{"WEAPONSPEC_REF_FIRINGMETHOD_CONSUMPTION", &WeaponSpec::setFiringMethodConsumption},
		{"WEAPONSPEC_REF_FIRINGMETHOD_CONSUMPTION_BY_CHARGING", &WeaponSpec::setFiringMethodConsumptionByCharging},
		{"WEAPONSPEC_REF_FIRINGMETHOD_ERRORANGLE", &WeaponSpec::setFiringMethodErrorAngle},
		{"WEAPONSPEC_REF_FIRINGMETHOD_FIREDELAY", &WeaponSpec::setFiringMethodComboFireDelay},
		{"WEAPONSPEC_REF_FIRINGMETHOD_MAXDISTANCE", &WeaponSpec::setFiringMethodMaxDistance},
		{"WEAPONSPEC_REF_FIRINGMETHOD_MINDISTANCE", &WeaponSpec::setFiringMethodMinDistance},
		{"WEAPONSPEC_REF_FIRINGMETHOD_CHARGING_LEVEL_1_CREATE_RADIATE_MAXNUM", &WeaponSpec::setFiringMethodChargingLevel1CreateRadiateMaxNum},
		{"WEAPONSPEC_REF_FIRINGMETHOD_CHARGING_LEVEL_2_CREATE_RADIATE_MAXNUM", &WeaponSpec::setFiringMethodChargingLevel2CreateRadiateMaxNum},
		{"WEAPONSPEC_REF_FIRINGMETHOD_CREATE_RADIATE_MAXANGBLE", &WeaponSpec::setFiringMethodCreateRadiateMaxAngBle},
		{"WEAPONSPEC_REF_FIRINGMETHOD_CREATE_RADIATE_MAXNUM", &WeaponSpec::setFiringMethodCreateRadiateMaxNum},
		{"WEAPONSPEC_REF_FIRINGMETHOD_FIRINGSTAT_MOVEMENT_SPEED", &WeaponSpec::setFiringMethodFiringStatMovementSpeed},
		{"WEAPONSPEC_REF_FIRINGMETHOD_GAUGE_LEVEL", &WeaponSpec::setFiringMethodGaugeLevel},
		{"WEAPONSPEC_REF_FIRINGMETHOD_CHARGING_LEVEL_1_CREATE_PARALLEL_MAXNUM", &WeaponSpec::setFiringMethodChargingLevel1CreateParallelMaxNum},
		{"WEAPONSPEC_REF_FIRINGMETHOD_CHARGING_LEVEL_2_CREATE_PARALLEL_MAXNUM", &WeaponSpec::setFiringMethodChargingLevel2CreateParallelMaxNum},
		{"WEAPONSPEC_REF_FIRINGMETHOD_CHARGING_LEVEL_1_ANIMATION_MOVEHORIZON", &WeaponSpec::setFiringMethodChargingLevel1AnimationMoveHorizon},
		{"WEAPONSPEC_REF_FIRINGMETHOD_CHARGING_LEVEL_2_ANIMATION_MOVEHORIZON", &WeaponSpec::setFiringMethodChargingLevel2AnimationMoveHorizon},
		{"WEAPONSPEC_REF_FIRINGMETHOD_GAUGE_AUTOREGEN", &WeaponSpec::setFiringMethodGaugeAutoRegen},
		{"WEAPONSPEC_REF_REMOTE_ANGLE", &WeaponSpec::setRemoteAngle},
		{"WEAPONSPEC_REF_REMOTE_ATTACKMULTIPLIER", &WeaponSpec::setRemoteAttackMultiplier},
		{"WEAPONSPEC_REF_REMOTE_DAMAGEONBOUND", &WeaponSpec::setRemoteDamageOnBound},
		{"WEAPONSPEC_REF_REMOTE_FOV", &WeaponSpec::setRemoteFOV},
		{"WEAPONSPEC_REF_REMOTE_LENGTH_X", &WeaponSpec::setRemoteLengthX},
		{"WEAPONSPEC_REF_REMOTE_LENGTH_Y", &WeaponSpec::setRemoteLengthY},
		{"WEAPONSPEC_REF_REMOTE_MAXDISTANCE", &WeaponSpec::setRemoteMaxDistance},
		{"WEAPONSPEC_REF_REMOTE_MAXSCALE", &WeaponSpec::setRemoteMaxScale},
		{"WEAPONSPEC_REF_REMOTE_MINSCALE", &WeaponSpec::setRemoteMinScale},
		{"WEAPONSPEC_REF_REMOTE_MAXSPEED", &WeaponSpec::setRemoteMaxSpeed},
		{"WEAPONSPEC_REF_REMOTE_PENETRATIONCOUNT", &WeaponSpec::setRemotePenetrationCount},
		{"WEAPONSPEC_REF_REMOTE_SIGHT", &WeaponSpec::setRemoteSight},
		{"WEAPONSPEC_REF_REMOTE_STATUS_RATE", &WeaponSpec::setRemoteStatusRate},
		{"WEAPONSPEC_REF_REMOTE_CRITICALRATE", &WeaponSpec::setRemoteCriticalRate},
		{"WEAPONSPEC_REF_REMOTE_SUBBOUNDLENGTH", &WeaponSpec::setRemoteSubBoundLenght},
		{"WEAPONSPEC_REF_ACTIONBASE_PARAM_1", &WeaponSpec::setActionBaseParam1},
		{"WEAPONSPEC_REF_STATUS_DISTANCE", &WeaponSpec::setStatusDistance},
		{"WEAPONSPEC_REF_STATUS_REGEN_AND_HEALTH", &WeaponSpec::setStatusRegenAndHealth},
		{"WEAPONSPEC_REF_STATUS_STAT_MOVEMENT_SPEED", &WeaponSpec::setStatusStatMovementSpeed},
		{"WEAPONSPEC_REF_STATUS_STAT_DEFENCE", &WeaponSpec::setStatusStatDefence},
		{"WEAPONSPEC_REF_STATUS_DURATION_TIME", &WeaponSpec::setStatusDurationTime},
		{"WEAPONSPEC_REF_STATUS_MAX_OVERLAP_COUNT", &WeaponSpec::setStatusMaxOverlapCount},
		{"WEAPONSPEC_REF_STATUS_DOT_DAMAGE_MULTIPLIER", &WeaponSpec::setStatusDotDamageMultiplier},
		{"WEAPONSPEC_REF_ATTACK", &WeaponSpec::setAttack},
		{"WEAPONSPEC_REF_STAT_AND_CRITICALDAMAGE", &WeaponSpec::setStatAndCriticalDamage},
		{"WEAPONSPEC_REF_STAT_AND_CRITICALRATE", &WeaponSpec::setStatAndCriticalRate}
	};

	const char* weaponSpecREF;
	float _temp = 0.0f;

	pNodeWeaponSpecRef.QueryStringAttribute("ref", &weaponSpecREF);
	pNodeWeaponSpecRef.QueryFloatAttribute("value", &_temp);

	// Look up the setter function and call it
	auto it = weaponSpecSetters.find(weaponSpecREF);
	if (it != weaponSpecSetters.end()) {
		(_weaponSpec.*(it->second))(_temp);
	}
	else {
		LOG("ERROR(SetWeaponREFSet): Unsupported WEAPONSPEC_REF %s", weaponSpecREF);
	}
}

GameSubModeType GameXmlContent::StringToGameSubModeType(const char* s)
{
	static const eastl::hash_map<eastl::string, GameSubModeType> gameModeMap = {
		{"GAME_SUB_MODE_DEATH_MATCH_NORMAL", GameSubModeType::GAME_SUB_MODE_DEATH_MATCH_NORMAL},
		{"GAME_SUB_MODE_OCCUPY_CORE", GameSubModeType::GAME_SUB_MODE_OCCUPY_CORE},
		{"GAME_SUB_MODE_OCCUPY_BUSH", GameSubModeType::GAME_SUB_MODE_OCCUPY_BUSH},
		{"GAME_SUB_MODE_GOT_AUTHENTIC", GameSubModeType::GAME_SUB_MODE_GOT_AUTHENTIC},
		{"GAME_SUB_MODE_GOT_TUTORIAL_BASIC", GameSubModeType::GAME_SUB_MODE_GOT_TUTORIAL_BASIC},
		{"GAME_SUB_MODE_GOT_TUTORIAL_EXPERT", GameSubModeType::GAME_SUB_MODE_GOT_TUTORIAL_EXPERT},
		{"GAME_SUB_MODE_GOT_FIRE_POWER", GameSubModeType::GAME_SUB_MODE_GOT_FIRE_POWER},
		{"GAME_SUB_MODE_GOT_ULTIMATE_TITAN", GameSubModeType::GAME_SUB_MODE_GOT_ULTIMATE_TITAN},
		{"GAME_SUB_MODE_SPORTS_RUN", GameSubModeType::GAME_SUB_MODE_SPORTS_RUN},
		{"GAME_SUB_MODE_SPORTS_SURVIVAL", GameSubModeType::GAME_SUB_MODE_SPORTS_SURVIVAL},
		{"GAME_SUB_MODE_STAGE_TUTORIAL", GameSubModeType::GAME_SUB_MODE_STAGE_TUTORIAL},
		{"GAME_SUB_MODE_STAGE_NORMAL", GameSubModeType::GAME_SUB_MODE_STAGE_NORMAL}
	};

	auto it = gameModeMap.find(s);
	if (it != gameModeMap.end()) {
		return it->second;
	}

	LOG("ERROR(StringToGameSubModeType): Unsupported subGameMode %s", s);
	return GameSubModeType::GAME_SUB_MODE_INVALID;
}

MapType GameXmlContent::StringToMapType(const char* s)
{
	static const eastl::hash_map<eastl::string, MapType> mapTypeMap = {
		{"E_MAP_TYPE_CITY", MapType::MAP_CITY},
		{"E_MAP_TYPE_INGAME", MapType::MAP_INGAME}
	};

	auto it = mapTypeMap.find(s);
	if (it != mapTypeMap.end()) {
		return it->second;
	}

	LOG("ERROR(StringToMapType): Unsupported map type %s", s);
	return MapType::MAP_INVALID; // Assuming this exists
}

bool GameXmlContent::LoadMapList()
{
	XMLDocument doc;
	if (!LoadXMLFile(L"/MAPLIST.xml", doc)) return false;

	XMLElement* pMapElt = doc.FirstChildElement()->FirstChildElement()->FirstChildElement()->FirstChildElement();
	do {
		MapList mapList;
		i32 mapDocID = 0;
		pMapElt->QueryAttribute("_Index", &mapDocID);
		mapList.index = MapIndex(mapDocID);

		const char* levelFileTemp;
		pMapElt->QueryStringAttribute("_LevelFile", &levelFileTemp);
		mapList.levelFile = levelFileTemp;

		const char* mapTypeXml;
		pMapElt->QueryStringAttribute("_MapType", &mapTypeXml);

		mapList.mapType = StringToMapType(mapTypeXml);
		mapList.gameSubModeType = GameSubModeType::GAME_SUB_MODE_INVALID;

		if (mapList.mapType == MapType::MAP_INGAME) {
			const char* gameSubModeTypeXml;
			if (pMapElt->QueryStringAttribute("_GameSubModeType", &gameSubModeTypeXml) == XML_SUCCESS) {
				mapList.gameSubModeType = StringToGameSubModeType(gameSubModeTypeXml);
			}
			// training room doesn't have a gamesubmode, so this is OK
		}

		maplists.push_back(mapList);
		pMapElt = pMapElt->NextSiblingElement();
	} while (pMapElt);

	return true;
}

static char CollisionAssetNameLower(char c)
{
	return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c;
}

static bool CollisionAssetNameFromResKey(const char* resKey, FixedStr64* outName)
{
	if(!resKey) return false;
	const char* name = resKey;
	for(const char* it = resKey; *it; ++it) {
		if(*it == '\\' || *it == '/') name = it + 1;
	}
	const size_t length = EA::StdC::Strlen(name);
	if(length <= 4) return false;
	const char* extension = name + length - 4;
	if(extension[0] != '.' || CollisionAssetNameLower(extension[1]) != 'n' ||
		CollisionAssetNameLower(extension[2]) != 'i' || CollisionAssetNameLower(extension[3]) != 'f') {
		return false;
	}
	outName->assign(name, length - 4);
	return true;
}

static void ParseLevelProps(GameXmlContent::Map* map, XMLElement* pProps)
{
	if(!pProps) return;
	for(XMLElement* pProp = pProps->FirstChildElement("_PropData"); pProp; pProp = pProp->NextSiblingElement("_PropData")) {
		const char* enable = pProp->Attribute("cenable");
		if(!enable || CollisionAssetNameLower(enable[0]) != 't') continue;
		GameXmlContent::Map::CollisionProp prop;
		if(!CollisionAssetNameFromResKey(pProp->Attribute("ResKey"), &prop.assetName)) continue;
		pProp->QueryAttribute("x", &prop.pos.x);
		pProp->QueryAttribute("y", &prop.pos.y);
		pProp->QueryAttribute("z", &prop.pos.z);
		pProp->QueryAttribute("angx", &prop.rot.x);
		pProp->QueryAttribute("angy", &prop.rot.y);
		pProp->QueryAttribute("angz", &prop.rot.z);
		pProp->QueryAttribute("scale", &prop.scale);
		map->collisionProps.push_back(prop);
	}
}

bool GameXmlContent::LoadMapProps(Map* map, const wchar* levelDir)
{
	Path path = gameDataDir;
	PathAppend(path, LFMT(L"/%s/Level.xml", levelDir));
	i32 fileSize = 0;
	u8* fileData = FileOpenAndReadAll(path.data(), &fileSize);
	if(!fileData) {
		return true;
	}

	XMLDocument doc;
	const XMLError error = doc.Parse((char*)fileData, fileSize);
	memFree(fileData);
	if(error != XML_SUCCESS) {
		LOG("ERROR(LoadMapProps): error parsing '%ls' > '%s'", path.data(), doc.ErrorStr());
		return false;
	}

	XMLElement* pMapInfo = doc.FirstChildElement("MAP_INFO");
	XMLElement* pLevelInfo = pMapInfo ? pMapInfo->FirstChildElement("MAP_LEVEL_INFO") : nullptr;
	if(!pLevelInfo) {
		LOG("ERROR(LoadMapProps): missing MAP_LEVEL_INFO in '%ls'", path.data());
		return false;
	}
	ParseLevelProps(map, pLevelInfo->FirstChildElement("_LevelProps"));

	XMLElement* pLevelData = pLevelInfo->FirstChildElement("_LevelData");
	const char* referenceLevel = pLevelData ? pLevelData->Attribute("ReferenceLevel") : nullptr;
	if(referenceLevel && *referenceLevel) {
		wchar_t referencePath[256] = {0};
		wchar_t* dest = referencePath;
		for(const char* it = referenceLevel; *it; ++it) {
			if(dest + 1 >= referencePath + ARRAY_COUNT(referencePath)) break;
			*dest++ = (*it == '\\') ? L'/' : (wchar)*it;
		}
		*dest = 0;

		XMLDocument referenceDoc;
		if(!LoadXMLFile(LFMT(L"/%s/Level.xml", referencePath), referenceDoc)) return false;
		XMLElement* pReferenceMapInfo = referenceDoc.FirstChildElement("MAP_INFO");
		XMLElement* pReferenceInfo = pReferenceMapInfo ? pReferenceMapInfo->FirstChildElement("MAP_LEVEL_INFO") : nullptr;
		if(!pReferenceInfo) {
			LOG("ERROR(LoadMapProps): missing MAP_LEVEL_INFO in '%ls'", referencePath);
			return false;
		}
		ParseLevelProps(map, pReferenceInfo->FirstChildElement("_LevelProps"));
	}

	return true;
}

bool GameXmlContent::LoadMapByID(Map* map, MapIndex index)
{
	const MapList* mapList = FindMapListByID(index);
	if (!mapList){
		LOG("ERROR(LoadMapByID): Map not found %d", (i32)index);
		return false;
	}

	wchar_t tempPathData[256] = {0};
	wchar_t* tempPath = tempPathData;
	const char* levelFileString = mapList->levelFile.data();

	eastl::DecodePart(levelFileString, mapList->levelFile.data() + EA::StdC::Strlen(mapList->levelFile.data()), tempPath, tempPathData + sizeof(tempPathData));

	XMLDocument doc;
	if(!LoadXMLFile(LFMT(L"/%s/Spawn.xml", tempPathData), doc)) return false;

	XMLElement* pMapInfo = doc.FirstChildElement();
	XMLElement* pMapEntityCreature = pMapInfo->FirstChildElement();
	XMLElement* pSpawnElt = pMapEntityCreature->FirstChildElement();
	for(pSpawnElt = pMapEntityCreature->FirstChildElement(); pSpawnElt; pSpawnElt = pSpawnElt->NextSiblingElement()) {
		Map::Spawn spawn;
		pSpawnElt->QueryAttribute("dwDoc", (i32*)&spawn.docID);
		pSpawnElt->QueryAttribute("dwID", (i32*)&spawn.localID);
		pSpawnElt->QueryAttribute("kTranslate_x", &spawn.pos.x);
		pSpawnElt->QueryAttribute("kTranslate_y", &spawn.pos.y);
		pSpawnElt->QueryAttribute("kTranslate_z", &spawn.pos.z);
		pSpawnElt->QueryAttribute("kRotation_x", &spawn.rot.x);
		pSpawnElt->QueryAttribute("kRotation_y", &spawn.rot.y);
		pSpawnElt->QueryAttribute("kRotation_z", &spawn.rot.z);

		spawn.type = Map::Spawn::Type::NORMAL;
		bool returnPoint;
		if (pSpawnElt->QueryAttribute("ReturnPoint", &returnPoint) == XML_SUCCESS) {
			spawn.type = Map::Spawn::Type::SPAWN_POINT;
		}

		spawn.faction = Faction::INVALID;
		const char* teamString;
		if(pSpawnElt->QueryStringAttribute("team", &teamString) == XML_SUCCESS) {
			spawn.faction = StringToFaction(teamString);
		}

		pSpawnElt->QueryAttribute("dwType", &spawn.entityType);
		pSpawnElt->QueryAttribute("dwSpawnAnim", &spawn.spawnAnim);
		pSpawnElt->QueryAttribute("AIWanderDistOverride", &spawn.wanderDist);
		pSpawnElt->QueryAttribute("_TagID", &spawn.tagID);
		const char* actionStr = nullptr;
		if(pSpawnElt->QueryStringAttribute("strActionState", &actionStr) == XML_SUCCESS && actionStr) {
			spawn.actionState = ActionStateFromString(actionStr);
		}


		map->creatures.push_back(spawn);
	}

	XMLElement* pMapEntityDynamic = pMapEntityCreature->NextSiblingElement();
	for(XMLElement* pSpawnElt = pMapEntityDynamic->FirstChildElement(); pSpawnElt; pSpawnElt = pSpawnElt->NextSiblingElement()) {
		Map::Spawn spawn;
		pSpawnElt->QueryAttribute("dwDoc", (i32*)&spawn.docID);
		pSpawnElt->QueryAttribute("dwID", (i32*)&spawn.localID);
		pSpawnElt->QueryAttribute("kTranslate_x", &spawn.pos.x);
		pSpawnElt->QueryAttribute("kTranslate_y", &spawn.pos.y);
		pSpawnElt->QueryAttribute("kTranslate_z", &spawn.pos.z);
		pSpawnElt->QueryAttribute("kRotation_x", &spawn.rot.x);
		pSpawnElt->QueryAttribute("kRotation_y", &spawn.rot.y);
		pSpawnElt->QueryAttribute("kRotation_z", &spawn.rot.z);

		spawn.type = Map::Spawn::Type::NORMAL;

		spawn.faction = Faction::INVALID;
		const char* teamString;
		if(pSpawnElt->QueryStringAttribute("team", &teamString) == XML_SUCCESS) {
			spawn.faction = StringToFaction(teamString);
		}

		pSpawnElt->QueryAttribute("dwType", &spawn.entityType);
		pSpawnElt->QueryAttribute("dwSpawnAnim", &spawn.spawnAnim);
		pSpawnElt->QueryAttribute("AIWanderDistOverride", &spawn.wanderDist);
		pSpawnElt->QueryAttribute("_TagID", &spawn.tagID);
		const char* actionStr = nullptr;
		if(pSpawnElt->QueryStringAttribute("strActionState", &actionStr) == XML_SUCCESS && actionStr) {
			spawn.actionState = ActionStateFromString(actionStr);
		}


		map->dynamic.push_back(spawn);
	}


	// Areas
	XMLDocument areasXml;
	if(!LoadXMLFile(LFMT(L"/%s/Area.xml", tempPathData), areasXml)) return false;

	pMapInfo = areasXml.FirstChildElement();
	XMLElement* pMapAreaInfo = pMapInfo->FirstChildElement();
	for(XMLElement* pAreaList = pMapAreaInfo->FirstChildElement(); pAreaList; pAreaList = pAreaList->NextSiblingElement()) {
		Map::Area area;
		pAreaList->QueryAttribute("dwID", &area.ID);
		pAreaList->QueryAttribute("dwType", &area.type);
		// TODO: hard to judge what width, height and length represent
		pAreaList->QueryAttribute("fWidth", &area.size.z);
		pAreaList->QueryAttribute("fHeight", &area.size.y);
		pAreaList->QueryAttribute("fLength", &area.size.x);
		pAreaList->QueryAttribute("kTranslate_x", &area.pos.x);
		pAreaList->QueryAttribute("kTranslate_y", &area.pos.y);
		pAreaList->QueryAttribute("kTranslate_z", &area.pos.z);
		pAreaList->QueryAttribute("kRotation_x", &area.rot.x);
		pAreaList->QueryAttribute("kRotation_y", &area.rot.y);
		pAreaList->QueryAttribute("kRotation_z", &area.rot.z);
		pAreaList->QueryAttribute("layer", &area.layer);
		map->areas.push_back(area);
	}

	if(!LoadMapProps(map, tempPathData)) return false;

	return true;
}


bool GameXmlContent::LoadLobby(MapIndex index)
{
	const MapList* map = FindMapListByID(index);
	if (!map) {
		LOG("ERROR(LoadLobby): Map not found %d", (i32)index);
		return false;
	};

	if (map->mapType != MapType::MAP_CITY)
	{
		LOG("ERROR(LoadLobby): Map index: %d is not from MapType MAP_CITY", (i32)index);
		return false;
	}

	return LoadMapByID(&mapLobby, index);
}

bool GameXmlContent::LoadPvpDeathmach()
{
	const MapList* map = FindMapListByID(MapIndex::PVP_DEATHMATCH);
	if (!map) {
		LOG("ERROR(LoadPvpDeathmach): Map not found %d", (i32)MapIndex::PVP_DEATHMATCH);
		return false;
	};

	return LoadMapByID(&mapPvpDeathMatch, MapIndex::PVP_DEATHMATCH);
}

bool GameXmlContent::LoadEntrySystems()
{
	XMLDocument docEntry;
	if(!LoadXMLFile(L"/Design/DOCUMENT/EntrySystemEX.xml", docEntry)) return false;

	for(XMLElement* pInfo = docEntry.FirstChildElement()->FirstChildElement();
		pInfo;
		pInfo = pInfo->NextSiblingElement()) {
		EntrySystem entry;
		if(pInfo->QueryIntAttribute("ID", &entry.ID) != XML_SUCCESS) continue;
		if(XMLElement* pSys = pInfo->FirstChildElement()) {
			const char* t = pSys->Attribute("_EntryType");
			if(t) entry.entryType = t;
		}
		for(XMLElement* pArea = pInfo->FirstChildElement()->FirstChildElement("_Area");
			pArea;
			pArea = pArea->NextSiblingElement("_Area")) {
			i32 areaID = 0;
			if(pArea->QueryIntAttribute("DATA", &areaID) != XML_SUCCESS) continue;
			if(entry.areas.size() < entry.areas.capacity()) entry.areas.push_back(AreaIndex(areaID));
		}
		if(entrySystems.size() < entrySystems.capacity()) entrySystems.push_back(entry);
	}

	XMLDocument docArea;
	if(!LoadXMLFile(L"/Design/DOCUMENT/AREALIST.xml", docArea)) return false;

	for(XMLElement* pInfo = docArea.FirstChildElement()->FirstChildElement();
		pInfo;
		pInfo = pInfo->NextSiblingElement()) {
		AreaStages area;
		i32 areaDocID = 0;
		if(pInfo->QueryIntAttribute("ID", &areaDocID) != XML_SUCCESS) continue;
		area.ID = AreaIndex(areaDocID);
		for(XMLElement* pStage = pInfo->FirstChildElement()->FirstChildElement("_StageList");
			pStage;
			pStage = pStage->NextSiblingElement("_StageList")) {
			i32 stageID = 0;
			if(pStage->QueryIntAttribute("_NormalStageIndex", &stageID) != XML_SUCCESS) continue;
			if(stageID != 0 && area.stages.size() < area.stages.capacity()) area.stages.push_back(StageIndex(stageID));
		}
		if(areaStages.size() < areaStages.capacity()) areaStages.push_back(area);
	}

	XMLDocument docSchedule;
	if(!LoadXMLFile(L"/Design/DOCUMENT/SCHEDULE.xml", docSchedule)) return false;

	for(XMLElement* pInfo = docSchedule.FirstChildElement()->FirstChildElement();
		pInfo;
		pInfo = pInfo->NextSiblingElement()) {
		XMLElement* pEvent = pInfo->FirstChildElement();
		if(!pEvent) continue;
		XMLElement* pEntry = pEvent->FirstChildElement("_ENTRYSYSTEM");
		if(!pEntry) continue;
		i32 entryID = 0;
		if(pEntry->QueryIntAttribute("_Index", &entryID) != XML_SUCCESS) continue;
		XMLElement* pAreaList = pEvent->FirstChildElement("_AREA_LIST");
		if(!pAreaList) continue;
		for(auto& entry : entrySystems) {
			if(entry.ID != entryID) continue;
			for(XMLElement* pArea = pAreaList->FirstChildElement("_AREA");
				pArea;
				pArea = pArea->NextSiblingElement("_AREA")) {
				i32 areaID = 0;
				if(pArea->QueryIntAttribute("_AreaIndex", &areaID) != XML_SUCCESS) continue;
				if(areaID != 0 && entry.scheduleAreas.size() < entry.scheduleAreas.capacity()) entry.scheduleAreas.push_back(AreaIndex(areaID));
			}
		}
	}

LOG("Loaded %d entry systems, %d areas", (i32)entrySystems.size(), (i32)areaStages.size());
return true;
}



bool GameXmlContent::HasEntrySystem(i32 entryID) const
{
	for(auto& entry : entrySystems) {
		if(entry.ID == entryID) return true;
	}
	return false;
}

bool GameXmlContent::FindQueueAreaStage(i32 entryID, AreaIndex* outAreaIndex, StageIndex* outStageIndex) const
{
	for(auto& entry : entrySystems) {
		if(entry.ID != entryID) continue;
		for(auto areaID : entry.areas) {
			for(auto& area : areaStages) {
				if(area.ID != areaID) continue;
				if(area.stages.empty()) continue;
				*outAreaIndex = area.ID;
				*outStageIndex = area.stages[0];
				return true;
			}
		}
		for(auto areaID : entry.scheduleAreas) {
			for(auto& area : areaStages) {
				if(area.ID != areaID) continue;
				if(area.stages.empty()) continue;
				*outAreaIndex = area.ID;
				*outStageIndex = area.stages[0];
				return true;
			}
		}
		return false;
	}
	return false;
}

bool GameXmlContent::LoadStageMaps()
{
	XMLDocument doc;
	if(!LoadXMLFile(L"/Design/DOCUMENT/STAGELIST.xml", doc)) return false;

	for(XMLElement* pInfo = doc.FirstChildElement()->FirstChildElement();
		pInfo;
		pInfo = pInfo->NextSiblingElement()) {
		StageMaps stage;
		i32 stageDocID = 0;
		if(pInfo->QueryIntAttribute("ID", &stageDocID) != XML_SUCCESS) continue;
		stage.ID = StageIndex(stageDocID);
		XMLElement* pStage = pInfo->FirstChildElement();
		if(!pStage) continue;
		pStage->QueryIntAttribute("_JoinMemberMax", &stage.joinMemberMax);
		XMLElement* pWorldMap = pStage->FirstChildElement("_WORLD_STAGE_MAP");
		if(!pWorldMap) continue;
		for(XMLElement* pGroup = pWorldMap->FirstChildElement("_WORLD_STAGE_MAP_GROUP");
			pGroup;
			pGroup = pGroup->NextSiblingElement("_WORLD_STAGE_MAP_GROUP")) {
			for(XMLElement* pMap = pGroup->FirstChildElement("_WORLD_STAGE_MAPINFO");
				pMap;
				pMap = pMap->NextSiblingElement("_WORLD_STAGE_MAPINFO")) {
				i32 mapID = 0;
				if(pMap->QueryIntAttribute("_Index", &mapID) != XML_SUCCESS) continue;
				if(mapID != 0 && stage.maps.size() < stage.maps.capacity()) stage.maps.push_back(MapIndex(mapID));
			}
		}
		if(!stage.maps.empty() && stageMaps.size() < stageMaps.capacity()) stageMaps.push_back(stage);
	}

	LOG("Loaded %d stage maps", (i32)stageMaps.size());
	return true;
}

bool GameXmlContent::FindStageMap(StageIndex stageID, MapIndex* outMapIndex) const
{
	for(auto& stage : stageMaps) {
		if(stage.ID != stageID) continue;
		if(stage.maps.empty()) return false;
		*outMapIndex = stage.maps[0];
		return true;
	}
	return false;
}

const GameXmlContent::StageMaps* GameXmlContent::FindStageMaps(StageIndex stageID) const
{
	for(auto& stage : stageMaps) {
		if(stage.ID == stageID) return &stage;
	}
	return nullptr;
}
bool GameXmlContent::LoadBotCreatures()
{
	XMLDocument doc;
	if(!LoadXMLFile(L"/Design/DOCUMENT/CREATURE_MONSTER_BOT.xml", doc)) return false;

	for(XMLElement* pInfo = doc.FirstChildElement()->FirstChildElement();
		pInfo;
		pInfo = pInfo->NextSiblingElement()) {
		XMLElement* pEntity = pInfo->FirstChildElement("EntityComData");
		if(!pEntity) continue;
		const char* keyName = pEntity->Attribute("KEYNAME");
		if(!keyName || !EA::StdC::Strstr(keyName, "DeathMatch")) continue;

		i32 id = 0;
		if(pInfo->QueryIntAttribute("ID", &id) != XML_SUCCESS) continue;

		XMLElement* pStats = pInfo->FirstChildElement("StatsComData");
		if(!pStats) continue;
		const char* className = nullptr;
		pStats->QueryStringAttribute("_class", &className);
		if(!className) continue;

		auto found = masterClassStringMap.find(strHash(className));
		if(found == masterClassStringMap.end()) continue;
		if(deathMatchBotIndex.find(found->second->classType) != deathMatchBotIndex.end()) continue;
		deathMatchBotIndex.emplace(found->second->classType, (CreatureIndex)id);
	}

	LOG("Loaded %d deathmatch bot creatures", (i32)deathMatchBotIndex.size());
	return true;
}

CreatureIndex GameXmlContent::FindDeathMatchBotIndex(ClassType classType) const
{
	auto found = deathMatchBotIndex.find(classType);
	if(found == deathMatchBotIndex.end()) return CreatureIndex::Invalid;
	return found->second;
}


bool GameXmlContent::LoadGuildData()
{
	XMLDocument doc;
	if(!LoadXMLFile(L"/Design/GAMEINFO/Guild.xml", doc)) return false;

	XMLElement* pInfo = doc.FirstChildElement()->FirstChildElement("ST_GUILDINFO");
	if(!pInfo) return false;

	for(XMLElement* pLvl = pInfo->FirstChildElement("_GuildLevel");
		pLvl;
		pLvl = pLvl->NextSiblingElement("_GuildLevel")) {
		GuildLevelInfo lvl;
		if(pLvl->QueryIntAttribute("DATAKEY", &lvl.level) != XML_SUCCESS) continue;
		pLvl->QueryIntAttribute("_RequireGuildPoint", &lvl.requirePoint);
		pLvl->QueryIntAttribute("_GuildMedalGiftCount", &lvl.medalGiftCount);
		if(guildLevels.size() < guildLevels.capacity()) guildLevels.push_back(lvl);
	}

	XMLElement* pSkillSet = pInfo->FirstChildElement("_GuildSkillSet");
	if(pSkillSet) {
		for(XMLElement* pSkill = pSkillSet->FirstChildElement("_GuildSkill");
			pSkill;
			pSkill = pSkill->NextSiblingElement("_GuildSkill")) {
			GuildSkillInfo skill;
			const char* key = pSkill->Attribute("DATAKEY");
			if(!key) continue;
			skill.key = key;
			for(XMLElement* pLvl = pSkill->FirstChildElement("_GuildSkillLevel");
				pLvl;
				pLvl = pLvl->NextSiblingElement("_GuildSkillLevel")) {
				GuildSkillLevel sl;
				if(pLvl->QueryIntAttribute("DATAKEY", &sl.level) != XML_SUCCESS) continue;
				pLvl->QueryIntAttribute("_UnlockGuildLevel", &sl.unlockGuildLevel);
				pLvl->QueryIntAttribute("_Cost", &sl.cost);
				pLvl->QueryIntAttribute("_Value", &sl.value);
				if(skill.levels.size() < skill.levels.capacity()) skill.levels.push_back(sl);
			}
			if(guildSkills.size() < guildSkills.capacity()) guildSkills.push_back(skill);
		}
	}

	for(XMLElement* pEmblem = pInfo->FirstChildElement("_ValidGuildEmblem");
		pEmblem;
		pEmblem = pEmblem->NextSiblingElement("_ValidGuildEmblem")) {
		i32 emblem = 0;
		if(pEmblem->QueryIntAttribute("DATA", &emblem) != XML_SUCCESS) continue;
		if(emblem != 0 && validGuildEmblems.size() < validGuildEmblems.capacity()) validGuildEmblems.push_back(emblem);
	}

	if(XMLElement* pAct = pInfo->FirstChildElement("_MaxGuildActivityPointPerDay")) {
		if(XMLElement* pStage = pAct->FirstChildElement("_Stage")) {
			pStage->QueryIntAttribute("_Weekday", &guildActivityCapWeekday);
		}
	}

	LOG("Loaded %d guild levels, %d skills, %d emblems", (i32)guildLevels.size(), (i32)guildSkills.size(), (i32)validGuildEmblems.size());
	return true;
}

i32 GameXmlContent::GuildLevelForPoints(i32 points) const
{
	i32 level = 1;
	for(auto& l : guildLevels) {
		if(points >= l.requirePoint && l.level > level) level = l.level;
	}
	return level;
}

i32 GameXmlContent::GuildSkillValue(const char* key, i32 level) const
{
	for(auto& s : guildSkills) {
		if(s.key != key) continue;
		for(auto& l : s.levels) {
			if(l.level == level) return l.value;
		}
	}
	return 0;
}

bool GameXmlContent::LoadJukeboxSongs()
{
	XMLDocument doc;
	if(!LoadXMLFile(L"/JUKEBOX.xml", doc)) return false;

	// TODO: load spawns from "MAP_ENTITY_TYPE_DYNAMIC" as well
	XMLElement* pSongElt = doc.FirstChildElement()->FirstChildElement();
	do {
		Song song;
		pSongElt->QueryAttribute("ID", (i32*)&song.ID);

		XMLElement* pJukeboxElt = pSongElt->FirstChildElement();
		pJukeboxElt->QueryAttribute("_Time", &song.length);

		jukeboxSongs.push_back(song);

		pSongElt = pSongElt->NextSiblingElement();
	} while(pSongElt);

	return true;
}

static bool FileLoad(FileBuffer* out, const wchar* path)
{
	out->data = FileOpenAndReadAll(path, &out->size);
	if(!out->data) {
		LOG("ERROR(FileLoad): failed to open '%ls'", path);
		return false;
	}

	return true;
}

static void NarrowToWide(const char* src, wchar* dest, size_t destCount)
{
	size_t i = 0;
	for(; src[i] && i + 1 < destCount; ++i) {
		dest[i] = (wchar)(unsigned char)src[i];
	}
	dest[i] = 0;
}

bool GameXmlContent::LoadCollisionMeshes()
{
	static const char* collisionAssetNames[] = {
		"PVP_DeathMatch01_Collision",
		"PVP_DeathMatch01_Env",
		"PvP_Death_NM_Wall04",
		"PvP_StartDelay_Gate_01",
		"COH_Deco_Metalwire_FenceA_01",
		"COH_Deco_Metalwire_FenceA_03",
		"COH_Deco_Metalwire_FenceA_04",
		"COH_Deco_Metalwire_FenceA_05",
		"COH_Deco_Metalwire_FenceA_07",
		"COH_Deco_metal_consB_01",
		"COH_Deco_OutsideLampA_02",
		"COH_Deco_ContainerA_02",
		"COH_Deco_WoodPalette_barri_01",
		"COH_Deco_DrumA_01",
		"COH_Wall_mainA_01",
		"COH_Wall_PillarA_01",
		"LCR_Etc_DecoC_01",
		"COH_Lamp_StrreetLampA_01",
		"LCR_Sign_AdboardD_02",
		"LCR_Sign_AdboardD_03",
		"LCR_Sign_AdboardD_04",
	};
	STATIC_ASSERT(ARRAY_COUNT(collisionAssetNames) <= 32);

	for(size_t i = 0; i < ARRAY_COUNT(collisionAssetNames); ++i) {
		CollisionFile collisionFile;
		collisionFile.name = collisionAssetNames[i];
		wchar_t wideName[64];
		NarrowToWide(collisionAssetNames[i], wideName, ARRAY_COUNT(wideName));
		Path path = gameDataDir;
		PathAppend(path, LFMT(L"/%s.physx_static", wideName));
		if(!FileLoad(&collisionFile.file, path.data())) return false;
		collisionFiles.push_back(collisionFile);
	}

	XMLDocument actions;
	if(!LoadXMLFile(L"/ActionBase_Dynamic.xml", actions)) return false;
	struct SupportedDynamic
	{
		CreatureIndex docID;
		const char* assetName;
		u32 group;
	};
	const SupportedDynamic supported[] = {
		{ CreatureIndex(110040546), "PvP_StartDelay_Gate_01", 12 },
		{ CreatureIndex(110042602), "PvP_Death_NM_Wall04", 11 },
	};
	for(const auto& entry: supported) {
		auto& profile = dynamicCollisionProfiles.push_back();
		profile.docID = entry.docID;
		profile.assetName = entry.assetName;
		profile.group = entry.group;
		for(const XMLElement* row = actions.RootElement()->FirstChildElement(); row; row = row->NextSiblingElement()) {
			const char* className = row->Attribute("Class");
			const char* command = row->Attribute("CommandType");
			if(!className || strcmp(className, entry.assetName) || !command || strcmp(command, "PHYSICS")) continue;
			const char* stateName = row->Attribute("BehaviorState");
			ASSERT(stateName);
			const ActionStateID state = ActionStateFromString(stateName);
			if(state != ActionStateID::DYNAMIC_NORMAL_STAND && state != ActionStateID::DYNAMIC_OPEN && state != ActionStateID::DYNAMIC_CLOSE) continue;
			const char* param = row->Attribute("Param1");
			const char* targets = row->Attribute("Param2");
			ASSERT(param && targets);
			ASSERT(strcmp(param, "PHYSICS_ENABLE_REMOVE_TF") == 0 || strcmp(param, "PHYSICS_ENABLE_REMOVE_FF") == 0);
			ASSERT(strcmp(targets, "GuardrailMob|Collision") == 0 || strcmp(targets, "Collision|GuardrailMobCollision") == 0);
			f32 delay = 0.0f;
			const auto result = row->QueryFloatAttribute("Delay", &delay);
			ASSERT((result == XML_SUCCESS || result == XML_NO_ATTRIBUTE) && std::isfinite(delay) && delay >= 0.0f);
			for(const auto& existing: profile.actions) ASSERT(existing.state != state);
			ASSERT(profile.actions.size() < profile.actions.max_size());
			profile.actions.push_back({ state, delay, strcmp(param, "PHYSICS_ENABLE_REMOVE_TF") == 0 });
		}
		ASSERT(profile.actions.size() == 3);
	}

	return true;
}

bool GameXmlContent::LoadAnimationData()
{
	XMLDocument xmlAniLength;
	if(!LoadXMLFile(L"/AniLength.xml", xmlAniLength)) return false;

	struct SequenceLength
	{
		i32 ID;
		f32 length;
	};

	eastl::fixed_vector<SequenceLength, 18000, false>* aniLenList;
	eastl::fixed_hash_map<ClassType, Slice<SequenceLength>, 800> aniLenListMap;

	aniLenList = new eastl::remove_reference<decltype(*aniLenList)>::type();
	defer(delete aniLenList);

	for(XMLElement* pEntityType = xmlAniLength.FirstChildElement()->FirstChildElement();
		pEntityType;
		pEntityType = pEntityType->NextSiblingElement()) {

		for(XMLElement* pEntity = pEntityType->FirstChildElement();
			pEntity;
			pEntity = pEntity->NextSiblingElement()) {

			const char* _Key;
			pEntity->QueryStringAttribute("_Key", &_Key);
			//LOG("_Key='%s'", _Key);

			const i32 startIdx = aniLenList->size();

			for(XMLElement* pAnimationInfo = pEntity->FirstChildElement();
				pAnimationInfo;
				pAnimationInfo = pAnimationInfo->NextSiblingElement()) {

				i32 _SeqID;
				f32 _SeqTime;
				pAnimationInfo->QueryAttribute("_SeqID", &_SeqID);
				pAnimationInfo->QueryAttribute("_SeqTime", &_SeqTime);
				//LOG("%d %f", _SeqID, _SeqTime);

				aniLenList->push_back({ _SeqID, _SeqTime });
			}

			aniLenListMap.emplace(ClassTypeFromString(_Key), Slice<SequenceLength>(&(*aniLenList)[startIdx], aniLenList->size() - startIdx));
		}
	}

	XMLDocument xmlActionBase;
	if(!LoadXMLFile(L"/ActionBase.xml", xmlActionBase)) return false;

	struct ActionLoadRow
	{
		Action* action;
		ClassType classType;
		Action::Command cmd;
		i32 animIndex;
		i32 animId;
		i32 animLoop;
		const char* stance;
		u8 hasCommand;
	};

	eastl::fixed_vector<ActionLoadRow, 2048, false>* loadRows;
	loadRows = new eastl::remove_reference<decltype(*loadRows)>::type();
	defer(delete loadRows);

	ClassType prevMasterClassType = ClassType::NONE;
	ActionStateID prevActionID = ActionStateID::INVALID;
	i32 actionSliceStart = 0;
	i32 actionSliceCount = 0;
	Action* curAction = nullptr;

	for(XMLElement* pActionBase = xmlActionBase.FirstChildElement()->FirstChildElement();
		pActionBase;
		pActionBase = pActionBase->NextSiblingElement()) {

		const char* Class = nullptr;
		pActionBase->QueryStringAttribute("Class", &Class);
		eastl::fixed_string<char,64,false> classStr = Class;
		classStr.make_upper();

		const ClassType masterClassType = ClassTypeFromString(classStr.data());
		if(masterClassType != prevMasterClassType) {
			VERBOSE("%s:", classStr.data());

			if(actionSliceCount > 0) {
				actionListMap.emplace(prevMasterClassType, Slice<Action>(&actionList[actionSliceStart], actionSliceCount));
			}

			prevMasterClassType = masterClassType;
			actionSliceStart = actionList.size();
			actionSliceCount = 0;
			prevActionID = ActionStateID::INVALID;
		}

		const char* BehaviorState = nullptr;
		i32 AnimationId = -1;
		pActionBase->QueryStringAttribute("BehaviorState", &BehaviorState);
		pActionBase->QueryAttribute("AnimationId", &AnimationId);

		const ActionStateID actionID = ActionStateFromString(BehaviorState);
		ASSERT(actionID != ActionStateID::INVALID);

		if(actionID != prevActionID) {
			prevActionID = actionID;

			bool foundAction = false;
			for(int i = actionSliceStart; i < actionSliceStart+actionSliceCount; i++) {
				if(actionList[i].ID == actionID) {
					curAction = &actionList[i];
					foundAction = true;
					break;
				}
			}

			if(!foundAction) {
				actionList.push_back();
				curAction = &actionList.back();
				actionSliceCount++;
				curAction->ID = actionID;

				VERBOSE("	ID='%s' (%d)", ActionStateToString(curAction->ID), curAction->ID);
			}
		}


		i32 animIndex = -1;
		i32 animLoop = 1;
		pActionBase->QueryAttribute("AnimationIndex", &animIndex);
		pActionBase->QueryAttribute("AnimationLoop", &animLoop);
		if(animIndex == -1 && AnimationId != -1 && AnimationId != 0) {
			animIndex = 0;
		}
		if(animLoop < 1) {
			animLoop = 1;
		}

		ActionLoadRow row;
		row.action = curAction;
		row.classType = masterClassType;
		row.animIndex = animIndex;
		row.animId = AnimationId;
		row.animLoop = animLoop;
		row.stance = pActionBase->Attribute("Stance");
		row.hasCommand = 0;
		row.cmd = Action::Command();
		row.cmd.type = ActionCommand::Type::INVALID;
		row.cmd.delay = 0.0f;
		row.cmd.executeAt = 0.0f;
		row.cmd.completeAt = 0.0f;
		row.cmd.clipIndex = Action::Command::NoClip;

		const char* CommandType = nullptr;
		if(pActionBase->QueryStringAttribute("CommandType", &CommandType) == XMLError::XML_SUCCESS) {
			Action::Command& cmd = row.cmd;
			cmd.type = ActionCommand::TypeFromString(CommandType);
			if(pActionBase->QueryAttribute("Delay", &cmd.delay) != XMLError::XML_SUCCESS) {
				cmd.delay = 0.0f;
			}
			if(!std::isfinite(cmd.delay) || cmd.delay < 0.0f) {
				LOG("ERROR(LoadAnimationData): invalid Delay");
				return false;
			}
			cmd.executeAt = 0.0f;
			cmd.completeAt = 0.0f;
			row.hasCommand = 1;

			switch(cmd.type) {
				case ActionCommand::Type::MOVE: {
					const char* Param1 = 0;
					const char* Param2 = 0;
					pActionBase->QueryStringAttribute("Param1", &Param1);
					pActionBase->QueryStringAttribute("Param2", &Param2);

					cmd.move.preset = ActionCommand::MovePresetFromString(Param1);
					ASSERT(cmd.move.preset != ActionCommand::MovePreset::INVALID);
					cmd.move.distance = 0.0f;
					cmd.move.ignoreCollision = 0;

					if(Param2 != nullptr) {
						i32 ignoreUnits = 0;
						i32 r = EA::StdC::Sscanf(Param2, "%f|%d", &cmd.move.distance, &ignoreUnits);
						ASSERT(r == 2 && std::isfinite(cmd.move.distance));
						cmd.move.ignoreCollision = ignoreUnits != 0 ? 1 : 0;
					}
				} break;

				case ActionCommand::Type::REMOTE: {
					const char* TargetPreset;
					i32 RemoteIndex;
					pActionBase->QueryStringAttribute("TargetPreset", &TargetPreset);
					pActionBase->QueryAttribute("RemoteIndex", &RemoteIndex);

					cmd.remote.idx = RemoteIdx(RemoteIndex);
					cmd.remote.targetPreset = ActionCommand::TargetPresetFromString(TargetPreset);
					ASSERT(cmd.remote.targetPreset != ActionCommand::TargetPreset::INVALID);
				} break;

				case ActionCommand::Type::GRAPH_MOVE_HORZ: {
					pActionBase->QueryAttribute("Param1", &cmd.graphMoveHorz.distance);
					cmd.graphMoveHorz.ignoreCollision = 0;
					const char* graphParam2 = 0;
					pActionBase->QueryStringAttribute("Param2", &graphParam2);
					if(graphParam2 != nullptr) {
						i32 graphParam2A = 0;
						i32 graphParam2B = 0;
						if(EA::StdC::Sscanf(graphParam2, "%d|%d", &graphParam2A, &graphParam2B) == 2) {
							cmd.graphMoveHorz.ignoreCollision = graphParam2B != 0 ? 1 : 0;
						}
					}
				} break;

				case ActionCommand::Type::ROTATESPEED: {
					pActionBase->QueryAttribute("Param1", &cmd.rotateSpeed.speed);
				} break;
			}

			VERBOSE("		Command='%s' delay=%.2f", CommandType, cmd.delay);
			switch(cmd.type) {
				case ActionCommand::Type::MOVE: {
					VERBOSE("		  preset='%s'", ActionCommand::MovePresetToString(cmd.move.preset));
					VERBOSE("		  distance=%.2f", cmd.move.distance);
				} break;

				case ActionCommand::Type::GRAPH_MOVE_HORZ: {
					VERBOSE("		  distance=%f", cmd.graphMoveHorz.distance);
				} break;

				case ActionCommand::Type::ROTATESPEED: {
					VERBOSE("		  speed=%d", cmd.rotateSpeed.speed);
				} break;
			}
		}

		loadRows->push_back(row);
	}

	if(actionSliceCount > 0) {
		actionListMap.emplace(prevMasterClassType, Slice<Action>(&actionList[actionSliceStart], actionSliceCount));
	}

	foreach(action, actionList) {
		eastl::fixed_vector<ActionLoadRow*, 64, false> rows;
		foreach(it, (*loadRows)) {
			if(it->action == action) {
				rows.push_back(it);
			}
		}
		if(rows.empty()) {
			continue;
		}

		eastl::fixed_vector<const char*, 8, false> stances;
		foreach(it, rows) {
			const char* stance = (*it)->stance ? (*it)->stance : "";
			bool seen = false;
			foreach(s, stances) {
				if(EA::StdC::Strcmp(*s, stance) == 0) {
					seen = true;
					break;
				}
			}
			if(!seen) {
				stances.push_back(stance);
			}
		}
		if(stances.size() > 1) {
			const char* keep = nullptr;
			foreach(it, rows) {
				if((*it)->hasCommand && (*it)->cmd.type == ActionCommand::Type::GRAPH_MOVE_HORZ && (*it)->stance) {
					keep = (*it)->stance;
				}
			}
			if(!keep) {
				foreach(it, rows) {
					if((*it)->stance) {
						keep = (*it)->stance;
					}
				}
			}
			if(keep) {
				stances.clear();
				stances.push_back(keep);
			}
		}

		foreach(stanceIt, stances) {
			const char* stance = *stanceIt;
			eastl::fixed_vector<ActionLoadRow*, 64, false> group;
			foreach(it, rows) {
				const char* rowStance = (*it)->stance ? (*it)->stance : "";
				if(EA::StdC::Strcmp(rowStance, stance) == 0) {
					group.push_back(*it);
				}
			}
			for(i32 i = 1; i < (i32)group.size(); ++i) {
				ActionLoadRow* key = group[i];
				i32 j = i;
				while(j > 0) {
					ActionLoadRow* prev = group[j - 1];
					const i8 prevType = prev->hasCommand ? (i8)prev->cmd.type : (i8)-1;
					const i8 keyType = key->hasCommand ? (i8)key->cmd.type : (i8)-1;
					const bool less = key->animIndex < prev->animIndex || (key->animIndex == prev->animIndex && keyType < prevType);
					if(!less) {
						break;
					}
					group[j] = prev;
					--j;
				}
				group[j] = key;
			}

			const i32 clipBegin = (i32)action->clips.size();
			eastl::fixed_vector<f32, 8, false> clipStart;
			f32 running = 0.0f;
			i32 i = 0;
			while(i < (i32)group.size() && group[i]->animIndex < 0) {
				++i;
			}
			while(i < (i32)group.size()) {
				const i32 idx = group[i]->animIndex;
				i32 j = i;
				i32 maxLoop = 1;
				while(j < (i32)group.size() && group[j]->animIndex == idx) {
					if(group[j]->animLoop > maxLoop) {
						maxLoop = group[j]->animLoop;
					}
					++j;
				}
				f32 duration = 0.0f;
				if(group[i]->animId > 0) {
					auto foundSeq = aniLenListMap.find(group[i]->classType);
					if(foundSeq != aniLenListMap.end()) {
						foreach_const(it, foundSeq->second) {
							if(it->ID == group[i]->animId) {
								duration = it->length;
								break;
							}
						}
					}
				}
				if(!std::isfinite(duration) || duration < 0.0f) {
					LOG("ERROR(LoadAnimationData): invalid AniLength");
					return false;
				}
				ASSERT(maxLoop >= 1);
				ASSERT(action->clips.size() < action->clips.capacity());
				Action::Clip clip;
				clip.animationIndex = idx;
				clip.animationID = group[i]->animId;
				clip.duration = duration;
				clip.loopCount = (u32)maxLoop;
				action->clips.push_back(clip);
				clipStart.push_back(running);
				running += duration * (f32)maxLoop;
				i = j;
			}
			if(running > 0.0f) {
				action->seqLength = running;
			}

			foreach(it, group) {
				ActionLoadRow* row = *it;
				if(!row->hasCommand) {
					continue;
				}
				f32 start = 0.0f;
				Action::Command cmd = row->cmd;
				cmd.clipIndex = Action::Command::NoClip;
				if(row->animIndex >= 0) {
					for(i32 c = 0; c < (i32)clipStart.size(); ++c) {
						if(action->clips[clipBegin + c].animationIndex == row->animIndex) {
							start = clipStart[c];
							cmd.clipIndex = (u8)(clipBegin + c);
							break;
						}
					}
					ASSERT(cmd.clipIndex != Action::Command::NoClip);
				}
				if(cmd.type == ActionCommand::Type::STATE_BLOCK) {
					cmd.executeAt = start;
					cmd.completeAt = start + cmd.delay;
				}
				else if(cmd.type == ActionCommand::Type::GRAPH_MOVE_HORZ) {
					cmd.executeAt = start;
					cmd.completeAt = start;
				}
				else {
					cmd.executeAt = cmd.delay + start;
					cmd.completeAt = cmd.executeAt;
				}
				action->commands.push_back(cmd);
				VERBOSE("		executeAt=%.2f completeAt=%.2f", cmd.executeAt, cmd.completeAt);
			}
		}
		for(i32 i = 1; i < (i32)action->commands.size(); ++i) {
			const Action::Command key = action->commands[i];
			i32 j = i;
			while(j > 0 && action->commands[j - 1].executeAt > key.executeAt) {
				action->commands[j] = action->commands[j - 1];
				--j;
			}
			action->commands[j] = key;
		}
	}

	XMLDocument warpCompletion;
	if(!LoadXMLFile(L"/WarpCompletion.xml", warpCompletion)) return false;
	const XMLElement* warpRoot = warpCompletion.FirstChildElement("WarpCompletion");
	ASSERT(warpRoot);
	eastl::fixed_vector<Action*, 8, false> configuredWarps;
	for(const XMLElement* profile = warpRoot->FirstChildElement(); profile; profile = profile->NextSiblingElement()) {
		const char* className = profile->Attribute("class");
		const char* actionName = profile->Attribute("action");
		i32 animation = 0;
		bool deferred = true;
		ASSERT(strcmp(profile->Name(), "Profile") == 0 && className && actionName);
		ASSERT(EA::StdC::Strncmp(className, "CLASS_TYPE_", 11) == 0);
		ASSERT(profile->QueryIntAttribute("finalAnimation", &animation) == XML_SUCCESS);
		ASSERT(profile->QueryBoolAttribute("deferredFinalClip", &deferred) == XML_SUCCESS);
		auto found = actionListMap.find(ClassTypeFromString(className + 11));
		ASSERT(found != actionListMap.end());
		Action* matched = nullptr;
		foreach(action, found->second) {
			if(action->ID == ActionStateFromString(actionName)) {
				ASSERT(!matched);
				matched = action;
			}
		}
		ASSERT(matched && !matched->clips.empty() && matched->clips.back().animationID == animation);
		bool hasWarp = false;
		for(const auto& command: matched->commands) {
			hasWarp |= command.type == ActionCommand::Type::MOVE && command.move.preset == ActionCommand::MovePreset::WARP;
		}
		ASSERT(hasWarp && configuredWarps.size() < configuredWarps.capacity());
		for(const auto* existing: configuredWarps) ASSERT(existing != matched);
		configuredWarps.push_back(matched);
		matched->deferredFinalClip = deferred;
	}
	for(auto& action: actionList) {
		for(const auto& command: action.commands) {
			if(command.type != ActionCommand::Type::MOVE || command.move.preset != ActionCommand::MovePreset::WARP) continue;
			ASSERT(eastl::find(configuredWarps.begin(), configuredWarps.end(), &action) != configuredWarps.end());
			break;
		}
	}

	return true;
}

bool GameXmlContent::LoadRemoteData()
{
	// TODO: use these everywhere?
#define ELT_GET_STR(COMP, STR)\
	const char* STR = 0;\
	pComp->QueryStringAttribute(#STR, &STR)\

#define ELT_GET(COMP, T, V, V_DEFAULT)\
	T V = V_DEFAULT;\
	pComp->QueryAttribute(#V, &V)\

	XMLDocument xml;
	if(!LoadXMLFile(L"/REMOTE_PC.xml", xml)) return false;

	for(XMLElement* pEntityInfo = xml.FirstChildElement()->FirstChildElement();
		pEntityInfo;
		pEntityInfo = pEntityInfo->NextSiblingElement()) {

		Remote remote;

		const char* KEYNAME = nullptr;
		i32 ID = 0;
		pEntityInfo->QueryStringAttribute("KEYNAME", &KEYNAME);
		pEntityInfo->QueryAttribute("ID", &ID);

		remote.ID = RemoteIdx(ID);

		VERBOSE("Remote: { ID=%u, KEYNAME='%s' }", ID, KEYNAME);

		for(XMLElement* pComp = pEntityInfo->FirstChildElement();
			pComp;
			pComp = pComp->NextSiblingElement()) {
			const char* compName = pComp->Name();

			if((EA::StdC::Strcmp("RemoteBoundComData2", compName) == 0)) {
				ELT_GET(pComp, i32, _LengthX, 0);
				ELT_GET(pComp, i32, _LengthY, 0);
				ELT_GET(pComp, i32, _LengthZ, 0);
				ELT_GET_STR(pComp, _Type);
				ELT_GET_STR(pComp, _DamageGroup);
				ELT_GET(pComp, bool, _VsDynamic, false);
				ELT_GET(pComp, bool, _VsNPC_Monster, false);
				ELT_GET(pComp, bool, _VsPC, false);

				remote.boundType = Remote::BoundTypeFromString(_Type);
				remote.damageGroup = Remote::DamageGroupFromString(_DamageGroup);
				remote.vs =
					(_VsDynamic << Remote::VS_DYNAMIC) |
					(_VsNPC_Monster << Remote::VS_NPC_MONSTER) |
					(_VsPC << Remote::VS_PLAYER_CHARACTER);

				VERBOSE("	_LengthX=%d _LengthY=%d _LengthZ=%d", _LengthX, _LengthY, _LengthZ);
				VERBOSE("	_DamageGroup=%s _Type=%s _VsX=%#x", Remote::DamageGroupToString(remote.damageGroup), Remote::BoundTypeToString(remote.boundType), remote.vs);
			}

			else if((EA::StdC::Strcmp("RemoteComData2", compName) == 0)) {
				ELT_GET(pComp, i32, _ActivateCount, 0);
				ELT_GET(pComp, i32, _AttackMultiplier, 0);

				const char* _BehaviorType = 0;
				pComp->QueryStringAttribute("_BehaviorType", &_BehaviorType);
				if(_BehaviorType) {
					remote.behaviorType = Remote::BehaviourTypeFromString(_BehaviorType);
				}

				VERBOSE("	_ActivateCount=%d _ActivateMultiplier=%d", _ActivateCount, _AttackMultiplier);
				VERBOSE("	_BehaviorType=%s", Remote::BehaviourTypeToString(remote.behaviorType));
			}
		}

		remoteMap.emplace(remote.ID, remote);
	}

	return true;
}

bool GameXmlContent::Load()
{
	LOG("Loading GameContent...");

	bool r = LoadMasterDefinitions();
	if(!r) return false;

	r = LoadJumpMotion();
	if(!r) return false;

	r = LoadCharacterBaseStats();
	if(!r) return false;


	r = LoadMasterSkinsDefinitions();
	if(!r) return false;

	r = LoadMasterWeaponDefinitions();
	if(!r) return false;

	r = LoadMasterDefinitionsModel();
	if (!r) return false;

	r = LoadMapList();
	if (!r) return false;

	r = LoadLobby(MapIndex::LOBBY_NORMAL);
	if (!r) return false;

	r = LoadPvpDeathmach();
	if (!r) return false;

	r = LoadJukeboxSongs();
	if(!r) return false;

	r = LoadEntrySystems();
	if(!r) return false;

	r = LoadStageMaps();
	if(!r) return false;

	r = LoadBotCreatures();
	if(!r) return false;


	r = LoadGuildData();
	if(!r) return false;

	r = LoadCollisionMeshes();
	if(!r) return false;

	ASSERT(mapPvpDeathMatch.collisionProps.size() <= mapPvpDeathMatch.collisionProps.capacity());
	foreach_const(prop, mapPvpDeathMatch.collisionProps) {
		bool found = false;
		foreach_const(collisionFile, collisionFiles) {
			if(strcmp(collisionFile->name.data(), prop->assetName.data()) == 0) {
				found = true;
				break;
			}
		}
		ASSERT(found);
	}

	r = LoadAnimationData();
	if(!r) return false;

	r = LoadHorizontalMotion();
	if(!r) return false;

	r = LoadRemoteData();
	if(!r) return false;

	/*
	LOG("Masters:");
	eastl::fixed_string<char,1024> buff;
	foreach(it, masters) {
		LOG("%s: ID=%d", it->className.data(), (i32)it->ID);

		buff.clear();
		foreach(s, it->skillIDs) {
			buff.append(FMT("%d, ", *s));
		}
		LOG("	skills=[%s]", buff.data());

		buff.clear();
		foreach(s, it->skinIDs) {
			buff.append(FMT("%d, ", *s));
		}
		LOG("	skins=[%s]", buff.data());

		buff.clear();
		foreach(s, it->weaponIDs) {
			buff.append(FMT("%d, ", *s));
		}
		LOG("	weapons=[%s]", buff.data());
	}

	LOG("Lobby_Normal:");
	foreach(it, mapLobby.creatures) {
		LOG("Spawn :: docID=%d localID=%d pos=(%g, %g, %g) rot=(%g, %g, %g)", (i32)it->docID, it->localID, it->pos.x, it->pos.y, it->pos.z, it->rot.x, it->rot.y, it->rot.z);
	}

	LOG("Jukebox songs:");
	foreach(it, jukeboxSongs) {
		LOG("ID=%d length=%d", (i32)it->ID, it->length);
	}
	*/

	LOG("GameContent successfully loaded.");
	return true;
}

Faction GameXmlContent::StringToFaction(const char* s)
{
	static const eastl::hash_map<eastl::string, Faction> factionMap = {
		{"TEAM_RED", Faction::RED},
		{"TEAM_BLUE", Faction::BLUE},
		{"TEAM_DYNAMIC", Faction::DYNAMIC}
	};

	auto it = factionMap.find(s);
	return (it != factionMap.end()) ? it->second : Faction::INVALID;
}

// Returns CREATURE_TYPE_INVALID when it doesn't recognises the creature type.
CreatureType GameXmlContent::StringToCreatureType(const char* s)
{
	static const eastl::hash_map<eastl::string, CreatureType> creatureTypeMap = {
		{"CREATURE_TYPE_ALLY", CreatureType::CREATURE_TYPE_ALLY},
		{"CREATURE_TYPE_BOT", CreatureType::CREATURE_TYPE_BOT},
		{"CREATURE_TYPE_MONSTER", CreatureType::CREATURE_TYPE_MONSTER},
		{"CREATURE_TYPE_NPC", CreatureType::CREATURE_TYPE_NPC},
		{"CREATURE_TYPE_PC", CreatureType::CREATURE_TYPE_PC}
	};

	auto it = creatureTypeMap.find(s);
	if (it != creatureTypeMap.end()) {
		return it->second;
	}

	LOG("Unknown CreatureType: %s", s);
	return CreatureType::CREATURE_TYPE_INVALID;
}

// Returns ENTITY_INVALID when it doesn't recognises the entity type.
EntityType GameXmlContent::StringToEntityType(const char* s)
{
	static const eastl::hash_map<eastl::string, EntityType> entityTypeMap = {
		{"ENTITY_TYPE_CREATURE", EntityType::CREATURE},
		{"ENTITY_TYPE_DYNAMIC", EntityType::DYNAMIC},
		{"ENTITY_TYPE_ITEM", EntityType::ITEM},
		{"ENTITY_TYPE_SFX", EntityType::SFX},
		{"ENTITY_TYPE_TERRAIN", EntityType::TERRAIN}
	};

	auto it = entityTypeMap.find(s);
	if (it != entityTypeMap.end()) {
		return it->second;
	}

	LOG("Unknown EntityType: %s", s);
	return EntityType::INVALID;
}

int GameXmlContent::GetSkillSlotIndex(const char* skillSlot)
{
	static const eastl::hash_map<eastl::string, int> skillSlotMap = {
		{"SKILL_SLOT_1", 0},
		{"SKILL_SLOT_2", 1},
		{"SKILL_SLOT_3", 2},
		{"SKILL_SLOT_4", 3},
		{"SKILL_SLOT_UG", -2},         // Ultimate
		{"SKILL_SLOT_PASSIVE", -3},
		{"SKILL_SLOT_SHIRK", -4},
		{"SKILL_SLOT_BREAK_FALL", -5},
		{"SKILL_SLOT_COMBOSET", -6}
	};

	auto it = skillSlotMap.find(skillSlot);
	return (it != skillSlotMap.end()) ? it->second : -1;
}

SkillType GameXmlContent::StringToSkillType(const char* s)
{
	static const eastl::hash_map<eastl::string, SkillType> skillTypeMap = {
		{"SKILL_TYPE_COMBO", SkillType::COMBO},
		{"SKILL_TYPE_NORMAL", SkillType::NORMAL},
		{"SKILL_TYPE_PASSIVE", SkillType::PASSIVE},
		{"SKILL_TYPE_SHIRK", SkillType::SHIRK},
		{"SKILL_TYPE_STANCE", SkillType::STANCE},
		{"SKILL_TYPE_SUMMON", SkillType::SUMMON},
		{"SKILL_TYPE_TOGGLE", SkillType::TOGGLE},
		{"SKILL_TYPE_BREAKFALL", SkillType::BREAKFALL}
	};

	auto it = skillTypeMap.find(s);
	if (it != skillTypeMap.end()) {
		return it->second;
	}

	LOG("Unknown SkillType: %s", s);
	return SkillType::INVALID;
}

const GameXmlContent::MapList* GameXmlContent::FindMapListByID(MapIndex index) const
{
	foreach(it, maplists) {
		if (it->index == index) {
			return &(*it);
		}
	}
	return nullptr;
}

const GameXmlContent::Song* GameXmlContent::FindJukeboxSongByID(SongID songID) const
{
	foreach(it, jukeboxSongs) {
		if(it->ID == songID) {
			return &(*it);
		}
	}
	return nullptr;
}

const GameXmlContent::Master& GameXmlContent::GetMaster(ClassType classType) const
{
	auto found = masterClassTypeMap.find(classType);
	ASSERT(found != masterClassTypeMap.end());
	return *found->second;
}

const JumpMotion& GameXmlContent::GetJumpMotion(ClassType classType, JumpDirection direction) const
{
	ASSERT((size_t)direction < (size_t)JumpDirection::Count);
	const JumpMotion& motion = GetMaster(classType).jumpMotions[(size_t)direction];
	ASSERT(motion.duration > 0);
	return motion;
}

i32 GameXmlContent::WeaponTypeOf(ClassType classType, WeaponIndex weaponIndex) const
{
	const Master& master = GetMaster(classType);
	const i32 fam = (i32)weaponIndex / 10;
	auto match = [&](const eastl::fixed_vector<WeaponIndex,3,false>& ids) -> i32 {
		for(int i = 0; i < (int)ids.size(); i++) {
			if(ids[i] == weaponIndex || (i32)ids[i] / 10 == fam) return i + 1;
		}
		return 0;
	};
	i32 t = match(master.fairPvpWeaponIDs);
	if(t != 0) return t;
	t = match(master.defaultWeaponIDs);
	if(t != 0) return t;
	return 1;
}

const GameXmlContent::Action& GameXmlContent::GetSkillAction(ClassType classType, ActionStateID actionID) const
{
	auto found = actionListMap.find(classType);
	ASSERT(found != actionListMap.end());

	foreach_const(it, found->second) {
		if(it->ID == actionID) {
			return *it;
		}
	}

	ASSERT(0); // not found
	return actionListMap.cbegin()->second.front(); // unreachable
}

const Remote& GameXmlContent::GetRemote(RemoteIdx remoteID) const
{
	auto found = remoteMap.find(remoteID);
	ASSERT(found != remoteMap.end());
	return found->second;
}

bool GameXmlContentLoad()
{
	GameXmlContent* content = new GameXmlContent();
	g_GameXmlContent = content;
	return content->Load();
}

const GameXmlContent& GetGameXmlContent()
{
	return *g_GameXmlContent;
}

bool OpenMeshFile(const char* path, MeshFile* out)
{
	struct MeshFileHeader
	{
		u32 magic;
		u16 version;
		u16 count;
	};

	i32 fileSize;
	u8* fileBuff = fileOpenAndReadAll(path, &fileSize);
	if(!fileBuff) {
		LOG("ERROR: failed to open '%s'", path);
		return false;
	}

	out->fileData = fileBuff;

	ConstBuffer buff(fileBuff, fileSize);
	const MeshFileHeader& header = buff.Read<MeshFileHeader>();

	if(strncmp((char*)&header.magic, "MESH", 4) != 0) {
		WARN("Not a MESH file '%s'", path);
		return false;
	}

	if(header.version != 2) {
		WARN("Version not supported (%d) '%s'", header.version, path);
		return false;
	}

	for(int i = 0; i < header.count; i++) {
		const i32 nameLen = buff.Read<i32>();
		const char* name = (char*)buff.ReadRaw(nameLen);
		const u32 vertexCount = buff.Read<u32>();
		const u32 indexCount = buff.Read<u32>();
		const MeshFile::Vertex* vertices = (MeshFile::Vertex*)buff.ReadRaw(sizeof(MeshFile::Vertex) * vertexCount);
		const u16* indices = (u16*)buff.ReadRaw(sizeof(u16) * indexCount);

		MeshFile::Mesh& mesh = out->meshList.push_back();
		ASSERT(nameLen < 64);
		mesh.name.assign(name, nameLen);
		mesh.vertexCount = vertexCount;
		mesh.indexCount = indexCount;
		mesh.vertices = vertices;
		mesh.indices = indices;
	}
	return true;
}

namespace ActionCommand {

Type TypeFromString(const char* str)
{
	static const eastl::hash_map<eastl::string, Type> commandTypeMap = {
		{"STATE_BLOCK", Type::STATE_BLOCK},
		{"WEAPON_USE", Type::WEAPON_USE},
		{"MOVE", Type::MOVE},
		{"TELEPORT", Type::TELEPORT},
		{"ENTITY", Type::ENTITY},
		{"STATUS", Type::STATUS},
		{"REMOTE", Type::REMOTE},
		{"STATUS_SKILL_TARGET", Type::STATUS_SKILL_TARGET},
		{"REMOTE_SKILL_TARGET", Type::REMOTE_SKILL_TARGET},
		{"GRAPH_MOVE_HORZ", Type::GRAPH_MOVE_HORZ},
		{"FLY_MOVE", Type::FLY_MOVE},
		{"MOVESPEED", Type::MOVESPEED},
		{"ROTATESPEED", Type::ROTATESPEED},
		{"REGCOMBO", Type::REGCOMBO},
		{"SETSTANCE", Type::SETSTANCE},
		{"PHYSICS", Type::PHYSICS},
		{"AIOBJECT", Type::AIOBJECT},
		{"PUSH_OVERLAP", Type::PUSH_OVERLAP},
		{"POLYMORPH", Type::POLYMORPH},
		{"DIE_MODE", Type::DIE_MODE},
		{"SET_FLAG", Type::SET_FLAG},
		{"CLEAR_FLAG", Type::CLEAR_FLAG},
		{"FORCE_ROTATE", Type::FORCE_ROTATE},
		{"CALL_CHILD_SKILL", Type::CALL_CHILD_SKILL},
		{"LONG_JUMP", Type::LONG_JUMP},
		{"TALK", Type::TALK},
		{"EFFECT", Type::EFFECT},
		{"AI_ADJUST", Type::AI_ADJUST},
		{"INTERACTION", Type::INTERACTION},
		{"DEATHWORM_BOUND", Type::DEATHWORM_BOUND},
		{"UI", Type::UI},
		{"CHANGE_MESH", Type::CHANGE_MESH}
	};

	auto it = commandTypeMap.find(str);
	return (it != commandTypeMap.end()) ? it->second : Type::INVALID;
}

MovePreset MovePresetFromString(const char* str)
{
	static const eastl::hash_map<eastl::string, MovePreset> movePresetMap = {
		{"MOVE_PRESET_SEE_TARGET", MovePreset::SEE_TARGET},
		{"MOVE_PRESET_ROTATE", MovePreset::ROTATE},
		{"MOVE_PRESET_LIFTED", MovePreset::LIFTED},
		{"MOVE_PRESET_GRAPH", MovePreset::GRAPH},
		{"MOVE_PRESET_GRAPH_GROUND", MovePreset::GRAPH_GROUND},
		{"MOVE_PRESET_MOVE_NONE", MovePreset::MOVE_NONE},
		{"MOVE_PRESET_GOTO_CURRENT_TARGET", MovePreset::GOTO_CURRENT_TARGET},
		{"MOVE_PRESET_GOTO_CURRENT_TARGET_CHASE", MovePreset::GOTO_CURRENT_TARGET_CHASE},
		{"MOVE_PRESET_SEE_CURRENT_TARGET", MovePreset::SEE_CURRENT_TARGET},
		{"MOVE_PRESET_AFTERIMAGE_MOVE", MovePreset::AFTERIMAGE_MOVE},
		{"MOVE_PRESET_TARGET_POS", MovePreset::TARGET_POS},
		{"MOVE_PRESET_TARGET_POS_LEAP", MovePreset::TARGET_POS_LEAP},
		{"MOVE_PRESET_WARP", MovePreset::WARP},
		{"MOVE_PRESET_WARP_TARGET_POS", MovePreset::WARP_TARGET_POS},
		{"MOVE_PRESET_GOTO_CURRENT_TARGET_THROUGH", MovePreset::GOTO_CURRENT_TARGET_THROUGH},
		{"MOVE_PRESET_GOTO_CURRENT_TARGET_THROUGH_CHASE", MovePreset::GOTO_CURRENT_TARGET_THROUGH_CHASE},
		{"MOVE_PRESET_SEE_MEMORIZED_TARGET", MovePreset::SEE_MEMORIZED_TARGET},
		{"MOVE_PRESET_CHASE_TARGET", MovePreset::CHASE_TARGET},
		{"MOVE_PRESET_CHASE_TARGET_ATTACK", MovePreset::CHASE_TARGET_ATTACK}
	};


	auto it = movePresetMap.find(str);
	if (it != movePresetMap.end()) {
		return it->second;
	}
	return MovePreset::INVALID;
}

const char* MovePresetToString(MovePreset p)
{
	if(p == MovePreset::SEE_TARGET) { return "SEE_TARGET"; }
	if(p == MovePreset::ROTATE) { return "ROTATE"; }
	if(p == MovePreset::LIFTED) { return "LIFTED"; }
	if(p == MovePreset::GRAPH) { return "GRAPH"; }
	if(p == MovePreset::GRAPH_GROUND) { return "GRAPH_GROUND"; }
	if(p == MovePreset::MOVE_NONE) { return "MOVE_NONE"; }
	if(p == MovePreset::GOTO_CURRENT_TARGET) { return "GOTO_CURRENT_TARGET"; }
	if(p == MovePreset::GOTO_CURRENT_TARGET_CHASE) { return "GOTO_CURRENT_TARGET_CHASE"; }
	if(p == MovePreset::SEE_CURRENT_TARGET) { return "SEE_CURRENT_TARGET"; }
	if(p == MovePreset::AFTERIMAGE_MOVE) { return "AFTERIMAGE_MOVE"; }
	if(p == MovePreset::TARGET_POS) { return "TARGET_POS"; }
	if(p == MovePreset::TARGET_POS_LEAP) { return "TARGET_POS_LEAP"; }
	if(p == MovePreset::WARP) { return "WARP"; }
	if(p == MovePreset::WARP_TARGET_POS) { return "WARP_TARGET_POS"; }
	if(p == MovePreset::GOTO_CURRENT_TARGET_THROUGH) { return "GOTO_CURRENT_TARGET_THROUGH"; }
	if(p == MovePreset::GOTO_CURRENT_TARGET_THROUGH_CHASE) { return "GOTO_CURRENT_TARGET_THROUGH_CHASE"; }
	if(p == MovePreset::SEE_MEMORIZED_TARGET) { return "SEE_MEMORIZED_TARGET"; }
	if(p == MovePreset::CHASE_TARGET) { return "CHASE_TARGET"; }
	if(p == MovePreset::CHASE_TARGET_ATTACK) { return "CHASE_TARGET_ATTACK"; }
	return "INVALID";
}

TargetPreset TargetPresetFromString(const char* str)
{
	static const eastl::hash_map<eastl::string, TargetPreset> targetPresetMap = {
		{"TARGET_SELF_FFF", TargetPreset::SELF_FFF},
		{"TARGET_SELF_FFF_1", TargetPreset::SELF_FFF_1},
		{"TARGET_SELF_TFF", TargetPreset::SELF_TFF},
		{"TARGET_SELF_TTF", TargetPreset::SELF_TTF},
		{"TARGET_SELF_TTT", TargetPreset::SELF_TTT},
		{"TARGET_POS_TTT_1", TargetPreset::POS_TTT_1},
		{"TARGET_POS_FFF", TargetPreset::POS_FFF},
		{"TARGET_POS_TFF", TargetPreset::POS_TFF},
		{"TARGET_POS_TFF_1_800_1000", TargetPreset::POS_TFF_1_800_1000},
		{"TARGET_LAST_CHILD_FFF", TargetPreset::LAST_CHILD_FFF},
		{"TARGET_LAST_CHILD_TFF", TargetPreset::LAST_CHILD_TFF},
		{"TARGET_CHILD_INDEX_FFF", TargetPreset::CHILD_INDEX_FFF},
		{"TARGET_MEMORIZED_TFT", TargetPreset::MEMORIZED_TFT},
		{"TARGET_CURRENT_FFF", TargetPreset::CURRENT_FFF},
		{"TARGET_LOCK_TFF", TargetPreset::LOCK_TFF},
		{"TARGET_MULTI_LOCKON_FFF", TargetPreset::MULTI_LOCKON_FFF}
	};

	auto it = targetPresetMap.find(str);
	return (it != targetPresetMap.end()) ? it->second : TargetPreset::INVALID;
}

const char* TargetPresetToString(TargetPreset p)
{
	if(p == TargetPreset::SELF_FFF) { return "TARGET_SELF_FFF"; }
	if(p == TargetPreset::SELF_FFF_1) { return "TARGET_SELF_FFF_1"; }
	if(p == TargetPreset::SELF_TFF) { return "TARGET_SELF_TFF"; }
	if(p == TargetPreset::SELF_TTF) { return "TARGET_SELF_TTF"; }
	if(p == TargetPreset::SELF_TTT) { return "TARGET_SELF_TTT"; }
	if(p == TargetPreset::POS_TTT_1) { return "TARGET_POS_TTT_1"; }
	if(p == TargetPreset::POS_FFF) { return "TARGET_POS_FFF"; }
	if(p == TargetPreset::POS_TFF) { return "TARGET_POS_TFF"; }
	if(p == TargetPreset::POS_TFF_1_800_1000) { return "TARGET_POS_TFF_1_800_1000"; }
	if(p == TargetPreset::LAST_CHILD_FFF) { return "TARGET_LAST_CHILD_FFF"; }
	if(p == TargetPreset::LAST_CHILD_TFF) { return "TARGET_LAST_CHILD_TFF"; }
	if(p == TargetPreset::CHILD_INDEX_FFF) { return "TARGET_CHILD_INDEX_FFF"; }
	if(p == TargetPreset::MEMORIZED_TFT) { return "TARGET_MEMORIZED_TFT"; }
	if(p == TargetPreset::CURRENT_FFF) { return "TARGET_CURRENT_FFF"; }
	if(p == TargetPreset::LOCK_TFF) { return "TARGET_LOCK_TFF"; }
	if(p == TargetPreset::MULTI_LOCKON_FFF) { return "TARGET_MULTI_LOCKON_FFF"; }
	return "INVALID";
}

}

Remote::BoundType Remote::BoundTypeFromString(const char* str)
{
	static const eastl::hash_map<eastl::string, BoundType> boundTypeMap = {
        {"E_BOUND_NONE", BoundType::E_BOUND_NONE},
        {"E_BOUND_RAY", BoundType::E_BOUND_RAY},
        {"E_BOUND_BOX", BoundType::E_BOUND_BOX},
        {"E_BOUND_CAPSULE", BoundType::E_BOUND_CAPSULE},
        {"E_BOUND_SPHERE", BoundType::E_BOUND_SPHERE},
        {"E_BOUND_BEAM", BoundType::E_BOUND_BEAM},
        {"E_BOUND_BEAM_NIF", BoundType::E_BOUND_BEAM_NIF},
        {"E_BOUND_LASER", BoundType::E_BOUND_LASER},
        {"E_BOUND_PHYSXPROP", BoundType::E_BOUND_PHYSXPROP},
        {"E_BOUND_HAMMER", BoundType::E_BOUND_HAMMER},
        {"E_BOUND_CASTER_MOVE_BOUND", BoundType::E_BOUND_CASTER_MOVE_BOUND}
    };

    auto it = boundTypeMap.find(str);
    return (it != boundTypeMap.end()) ? it->second : BoundType::INVALID;

}	

const char* Remote::BoundTypeToString(BoundType t)
{
	if(t == BoundType::E_BOUND_NONE) { return "E_BOUND_NONE"; }
	if(t == BoundType::E_BOUND_RAY) { return "E_BOUND_RAY"; }
	if(t == BoundType::E_BOUND_BOX) { return "E_BOUND_BOX"; }
	if(t == BoundType::E_BOUND_CAPSULE) { return "E_BOUND_CAPSULE"; }
	if(t == BoundType::E_BOUND_SPHERE) { return "E_BOUND_SPHERE"; }
	if(t == BoundType::E_BOUND_BEAM) { return "E_BOUND_BEAM"; }
	if(t == BoundType::E_BOUND_BEAM_NIF) { return "E_BOUND_BEAM_NIF"; }
	if(t == BoundType::E_BOUND_LASER) { return "E_BOUND_LASER"; }
	if(t == BoundType::E_BOUND_PHYSXPROP) { return "E_BOUND_PHYSXPROP"; }
	if(t == BoundType::E_BOUND_HAMMER) { return "E_BOUND_HAMMER"; }
	if(t == BoundType::E_BOUND_CASTER_MOVE_BOUND) { return "E_BOUND_CASTER_MOVE_BOUND"; }
	return "INVALID";
}

Remote::DamageGroup Remote::DamageGroupFromString(const char* str)
{
	static const eastl::hash_map<eastl::string, DamageGroup> damageGroupMap = {
	   {"eNONE", DamageGroup::eNONE},
	   {"eENEMY", DamageGroup::eENEMY},
	   {"eFRIEND", DamageGroup::eFRIEND},
	   {"eALL", DamageGroup::eALL}
	};

	auto it = damageGroupMap.find(str);
	return (it != damageGroupMap.end()) ? it->second : DamageGroup::INVALID;

}

const char* Remote::DamageGroupToString(DamageGroup g)
{
	if(g == DamageGroup::eNONE) { return "eNONE"; }
	if(g == DamageGroup::eENEMY) { return "eENEMY"; }
	if(g == DamageGroup::eFRIEND) { return "eFRIEND"; }
	if(g == DamageGroup::eALL) { return "eALL"; }
	return "INVALID";
}

Remote::BehaviorType Remote::BehaviourTypeFromString(const char* str)
{
	static const eastl::hash_map<eastl::string, BehaviorType> behaviorTypeMap = {
		{"E_REMOTE_BEHAVIOR_TYPE_NONETARGET", BehaviorType::NONETARGET},
		{"E_REMOTE_BEHAVIOR_TYPE_HOMING", BehaviorType::HOMING},
		{"E_REMOTE_BEHAVIOR_TYPE_RETURN", BehaviorType::RETURN},
		{"E_REMOTE_BEHAVIOR_TYPE_CASTER_TARGET", BehaviorType::CASTER_TARGET},
		{"E_REMOTE_BEHAVIOR_TYPE_BEAM", BehaviorType::BEAM},
		{"E_REMOTE_BEHAVIOR_TYPE_CHAIN", BehaviorType::CHAIN},
		{"E_REMOTE_BEHAVIOR_TYPE_GRAPH", BehaviorType::GRAPH},
		{"E_REMOTE_BEHAVIOR_TYPE_TARGET", BehaviorType::TARGET},
		{"E_REMOTE_BEHAVIOR_TYPE_FOLLOW_TARGET", BehaviorType::FOLLOW_TARGET},
		{"E_REMOTE_BEHAVIOR_TYPE_ATTACH_TARGET", BehaviorType::ATTACH_TARGET},
		{"E_REMOTE_BEHAVIOR_TYPE_ATTACH_MUZZLE", BehaviorType::ATTACH_MUZZLE},
		{"E_REMOTE_BEHAVIOR_TYPE_TARGET_GROUNDPOSITION", BehaviorType::TARGET_GROUNDPOSITION},
		{"E_REMOTE_BEHAVIOR_TYPE_ORBIT", BehaviorType::ORBIT}
	};

	auto it = behaviorTypeMap.find(str);
	return (it != behaviorTypeMap.end()) ? it->second : BehaviorType::INVALID;

}

const char* Remote::BehaviourTypeToString(BehaviorType t)
{
	if(t == BehaviorType::NONETARGET) { return "E_REMOTE_BEHAVIOR_TYPE_NONETARGET"; }
	if(t == BehaviorType::HOMING) { return "E_REMOTE_BEHAVIOR_TYPE_HOMING"; }
	if(t == BehaviorType::RETURN) { return "E_REMOTE_BEHAVIOR_TYPE_RETURN"; }
	if(t == BehaviorType::CASTER_TARGET) { return "E_REMOTE_BEHAVIOR_TYPE_CASTER_TARGET"; }
	if(t == BehaviorType::BEAM) { return "E_REMOTE_BEHAVIOR_TYPE_BEAM"; }
	if(t == BehaviorType::CHAIN) { return "E_REMOTE_BEHAVIOR_TYPE_CHAIN"; }
	if(t == BehaviorType::GRAPH) { return "E_REMOTE_BEHAVIOR_TYPE_GRAPH"; }
	if(t == BehaviorType::TARGET) { return "E_REMOTE_BEHAVIOR_TYPE_TARGET"; }
	if(t == BehaviorType::FOLLOW_TARGET) { return "E_REMOTE_BEHAVIOR_TYPE_FOLLOW_TARGET"; }
	if(t == BehaviorType::ATTACH_TARGET) { return "E_REMOTE_BEHAVIOR_TYPE_ATTACH_TARGET"; }
	if(t == BehaviorType::ATTACH_MUZZLE) { return "E_REMOTE_BEHAVIOR_TYPE_ATTACH_MUZZLE"; }
	if(t == BehaviorType::TARGET_GROUNDPOSITION) { return "E_REMOTE_BEHAVIOR_TYPE_TARGET_GROUNDPOSITION"; }
	if(t == BehaviorType::ORBIT) { return "E_REMOTE_BEHAVIOR_TYPE_ORBIT"; }
	return "INVALID";
}
