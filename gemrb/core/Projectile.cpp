// SPDX-FileCopyrightText: 2006 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Projectile.h"

#include "ie_stats.h"

#include "AnimationFactory.h"
#include "Debug.h"
#include "DisplayMessage.h"
#include "Game.h"
#include "GameData.h"
#include "GlobalTimer.h"
#include "Interface.h"
#include "Light.h"
#include "Map.h"
#include "ProjectileServer.h"
#include "RNG.h"
#include "ScriptedAnimation.h"
#include "Sprite2D.h"
#include "VEFObject.h"

#include "Logging/Logging.h"
#include "Scriptable/Actor.h"

namespace GemRB {

constexpr uint8_t PALSIZE = 32;

// different conversion than in Orientation.h
static const ieByte SixteenToFive2[MAX_ORIENT] = { 0, 1, 2, 3, 4, 3, 2, 1, 0, 1, 2, 3, 4, 3, 2, 1 };

static ProjectileServer* server = nullptr;

static const Color& GetTint(uint8_t gradient)
{
	// only pst has a palette of 32 shades, the others tint with the brightest one of 12
	if (core->HasFeature(GFFlags::PST_STATE_FLAGS)) {
		return core->GetPalette32(gradient)[PALSIZE / 2];
	}
	return core->GetPalette12(gradient)[0];
}

Projectile::Projectile() noexcept
{
	if (!server) {
		server = core->GetProjectileServer().get();
	}
	travelData.anim.resize(MAX_ORIENT);
	shadowAnim.resize(MAX_ORIENT);
}

AnimArray Projectile::CreateAnimations(const ResRef& bam, ieByte seq)
{
	auto af = gamedata->GetFactoryResourceAs<const AnimationFactory>(bam, IE_BAM_CLASS_ID);
	if (!af) {
		return AnimArray(MAX_ORIENT);
	}

	ieByte maxCycle = static_cast<ieByte>(af->GetCycleCount());
	if (!maxCycle) {
		return AnimArray(MAX_ORIENT);
	}

	if ((ExtFlags & PEF_CYCLE) && !seq) {
		seq = RAND<ieByte>(0, maxCycle - 1);
	}

	//this hack is needed because bioware .pro files are sometimes
	//reporting bigger face count than possible by the animation
	if (Aim > maxCycle) Aim = maxCycle;

	if (ExtFlags & PEF_PILLAR || StayTime) {
		Aim = maxCycle;
		return CreateCompositeAnimation(*af, seq);
	} else {
		return CreateOrientedAnimations(*af, seq);
	}
}

//Seq is the first cycle to use in the composite
//Aim is the number of cycles
AnimArray Projectile::CreateCompositeAnimation(const AnimationFactory& af, ieByte seq) const
{
	AnimArray anims(MAX_ORIENT);
	for (ieByte cycle = 0; cycle < Aim; cycle++) {
		AnimationFactory::index_t c = cycle + seq;
		auto a = af.GetCycle(c);
		if (!a) continue;

		//animations are started at a random frame position
		//Always start from 0, unless set otherwise
		if (!(ExtFlags & PEF_RANDOM)) {
			a->SetFrame(0);
		}

		a->gameAnimation = true;

		anims[cycle] = std::move(*a);
	}
	return anims;
}

//Seq is the cycle to use in case of single orientations
//Aim is the number of Orientations
// FIXME: seems inefficient that we load up MAX_ORIENT animations even for those with a single orientation (default case)
AnimArray Projectile::CreateOrientedAnimations(const AnimationFactory& af, ieByte seq) const
{
	AnimArray anims(MAX_ORIENT);
	for (ieByte cycle = 0; cycle < MAX_ORIENT; cycle++) {
		BlitFlags mirrorFlags = BlitFlags::NONE;
		AnimationFactory::index_t c;
		switch (Aim) {
			case 5:
				c = SixteenToFive2[cycle];
				// orientations go counter-clockwise, starting south
				if (cycle > 4 && cycle <= 8) {
					// top-left quadrant
					mirrorFlags = BlitFlags::MIRRORY;
				} else if (cycle > 8 && cycle < 12) {
					// top-right quadrant
					mirrorFlags = BlitFlags::MIRRORX | BlitFlags::MIRRORY;
				} else if (cycle >= 12 && cycle <= 15) {
					// bottom-right quadrant
					mirrorFlags = BlitFlags::MIRRORX;
				}
				break;
			case 9:
				c = SixteenToNine[cycle];
				if (cycle > 8) mirrorFlags = BlitFlags::MIRRORX;
				break;
			case 16:
				c = cycle;
				break;
			default:
				c = seq;
				break;
		}
		auto a = af.GetCycle(c);
		if (!a) continue;

		//animations are started at a random frame position
		//Always start from 0, unless set otherwise
		if (!(ExtFlags & PEF_RANDOM)) {
			a->SetFrame(0);
		}

		a->MirrorAnimation(mirrorFlags);
		a->gameAnimation = true;

		anims[cycle] = std::move(*a);
	}
	return anims;
}

//apply gradient colors
void Projectile::SetupPalette(const AnimArray& anim, Holder<Palette>& pal, const ieByte* gradients) const
{
	ieDword Colors[7];

	for (int i = 0; i < 7; i++) {
		Colors[i] = gradients[i];
	}
	GetPaletteCopy(anim, pal);
	if (pal) {
		*pal = SetupPaperdollColours(Colors, 0);
	}
}

void Projectile::GetPaletteCopy(const AnimArray& anims, Holder<Palette>& pal) const
{
	if (pal)
		return;
	for (const auto& anim : anims) {
		Holder<Sprite2D> spr = anim.GetFrame(0);
		if (spr) {
			pal = MakeHolder<Palette>(*spr->GetPalette());
			break;
		}
	}
}

//create another projectile with type-1 (iterate magic missiles and call lightning)
void Projectile::CreateIteration()
{
	auto pro = server->GetProjectileByIndex(type - 1);
	if (!(pro->ExtFlags & PEF_ITERATION)) return;
	pro->SetEffectsCopy(effects, Pos);
	pro->SetCaster(Caster, Level);
	if (ExtFlags & PEF_CURVE) {
		pro->bend = bend + 1;
		pro->Speed = Speed; // fix the different speed of MAGICMIS.pro compared to SPMAGMIS.pro
	}

	Projectile* inserted;
	if (FakeTarget) {
		inserted = area->AddProjectile(std::move(pro), Pos, FakeTarget, true);
	} else {
		inserted = area->AddProjectile(std::move(pro), Pos, Target, false);
	}
	// added by fuzzie, to make magic missiles instant, maybe wrong place
	inserted->Update();
}

void Projectile::GetSmokeAnim()
{
	size_t AvatarsRowNum = CharAnimations::GetAvatarsCount();

	// the last digit is the size of the puffs, see AddTrail
	unsigned int animID = SmokeAnimID & 0xfff0;

	for (size_t i = 0; i < AvatarsRowNum; ++i) {
		const AvatarStruct& as = CharAnimations::GetAvatarStruct(i);
		if (as.AnimID == animID) {
			smokebam = as.Prefixes[0];
			return;
		}
	}
	//turn off smoke animation if its animation was not found
	//you might want to issue some warning here
	travelData.flags &= ~TravelData::PTF_SMOKE;
}
// load animations, start sound
void Projectile::Setup()
{
	tint = ColorGray;
	timeStartStep = GetMilliseconds();

	const Actor* act = area->GetActorByGlobalID(Caster);
	if (act && ExtFlags & PEF_TEXT) {
		displaymsg->DisplayStringName(StrRef, GUIColors::LIGHTGREY, act, STRING_FLAGS::NONE);
	}
	SetupZPos();

	//falling = vertical
	//incoming = right side
	//both = left side
	if (ExtFlags & (PEF_FALLING | PEF_INCOMING)) {
		Pos.x = Destination.x;
		if (ExtFlags & PEF_INCOMING) {
			if (ExtFlags & PEF_FALLING) {
				Pos.x -= 200;
			} else {
				Pos.x += 200;
			}
		}
		Pos.y = Destination.y - 200;
		NextTarget(Destination);
	}

	if (ExtFlags & PEF_WALL) {
		if (act) {
			Orientation = act->GetOrientation();
		} else {
			Orientation = GetOrient(Pos, Destination);
		}
		NewOrientation = Orientation;
		Pos = Destination;
		duration = core->GetGame()->GameTime + Extension->Delay * Extension->ExplosionCount;
		InitExplodingPhase1(); // draw immediately
		// the wall area of effect is not circular
		SetupWall();
	}

	//cone area of effect always disables the travel flag
	//but also makes the caster immune to the effect
	if (Extension) {
		if (Extension->AFlags & PAF_CONE) {
			// no need to recalculate orientation
			// Pos and Destination should be the same here already and would then autoresolve to S
			Destination = Pos;
			ExtFlags |= PEF_NO_TRAVEL;
		}

		//this flag says the first explosion is delayed
		//(works for delaying triggers too)
		//getting the explosion count here, so an absent caster won't cut short
		//on the explosion count
		if (Extension->AFlags & (PAF_DELAY | PAF_TRIGGER_D)) {
			extensionDelay = Extension->Delay;
		} else {
			extensionDelay = 0;
		}
		extensionExplosionCount = CalculateExplosionCount();
	}

	//set any static tint
	if (ExtFlags & PEF_TINT) {
		StaticTint(GetTint(Gradients[0]));
	}

	// the flames of a fireball already have theirs, see SpawnChild
	if (!travelData.anim[0]) travelData.anim = CreateAnimations(BAMRes1, Seq1);

	if (travelData.flags & TravelData::PTF_SHADOW) {
		shadowAnim = CreateAnimations(BAMRes2, Seq2);
	}

	if (travelData.flags & TravelData::PTF_SMOKE) {
		GetSmokeAnim();
	}

	//there is no travel phase, create the projectile right at the target
	if (ExtFlags & PEF_NO_TRAVEL) {
		Pos = Destination;

		//the travel projectile should linger after explosion
		if (ExtFlags & PEF_POP) {
			//the explosion consists of a pop in/hold/pop out of the travel projectile (dimension door)
			if (travelData.anim[0] && shadowAnim[0]) {
				extensionDelay = travelData.anim[0].GetFrameCount() * 2 + shadowAnim[0].GetFrameCount();
				travelData.anim[0].flags |= Animation::Flags::Once;
				shadowAnim[0].flags |= Animation::Flags::Once;
			}
		} else if (travelData.anim[0]) {
			extensionDelay = StayTime ? StayTime : travelData.anim[0].GetFrameCount();
			travelData.anim[0].flags |= Animation::Flags::Once;
			if (StayTime) SetOrientation(S, false);
		}
	}

	if (travelData.flags & TravelData::PTF_COLOUR) {
		SetupPalette(travelData.anim, palette, Gradients);
	} else {
		palette = gamedata->GetPalette(PaletteRes);
	}

	if (travelData.flags & TravelData::PTF_TRANS && core->HasFeature(GFFlags::IWD_MAP_DIMENSIONS)) {
		// they don't add its light
		if (palette) {
			palette = MakeHolder<Palette>(*palette);
		} else {
			GetPaletteCopy(travelData.anim, palette);
		}
		if (palette) palette->SetBrightnessAsOpacity();
		travelData.flags &= ~TravelData::PTF_TRANS_BLEND;
	}

	if (travelData.flags & TravelData::PTF_LIGHT) {
		light = CreateLight(Size(LightX, LightY), LightZ);
	}

	auto config = core->GetAudioSettings().ConfigPresetByChannel(SFXChannel::Missile, Pos);
	if (SFlags & PSF_LOOPING) {
		config.loop = true;
	}

	travelData.sound = core->GetAudioPlayback().Play(FiringSound, config);

	//create more projectiles
	if (ExtFlags & PEF_ITERATION) {
		CreateIteration();
	}
}

Actor* Projectile::GetTarget()
{
	Actor* target;

	if (Target) {
		target = area->GetActorByGlobalID(Target);
		if (!target) return NULL;
		Actor* original = area->GetActorByGlobalID(Caster);
		if (!effects) {
			return target;
		}
		if (original == target && !effects.HasHostileEffects()) {
			effects.SetOwner(target);
			return target;
		}

		int res = effects.CheckImmunity(target);
		//resisted
		if (!res) {
			return NULL;
		}
		if (res == -1) {
			if (original) {
				Target = original->GetGlobalID();
				target = original;
			} else {
				Log(DEBUG, "Projectile", "GetTarget: caster not found, bailing out!");
				return NULL;
			}
		}
		effects.SetOwner(original);
		return target;
	} else {
		Log(DEBUG, "Projectile", "GetTarget: Target not set or dummy, using caster!");
	}
	target = area->GetActorByGlobalID(Caster);
	if (target) {
		effects.SetOwner(target);
	}
	return target;
}

void Projectile::SetDelay(int delay)
{
	extensionDelay = delay;
	ExtFlags |= PEF_FREEZE;
}

bool Projectile::FailedIDS(const Actor* target) const
{
	bool fail = !EffectQueue::match_ids(target, IDSType, IDSValue);
	if (ExtFlags & PEF_NOTIDS) {
		fail = !fail;
	}
	if (ExtFlags & PEF_BOTH) {
		if (!fail) {
			fail = !EffectQueue::match_ids(target, IDSType2, IDSValue2);
			if (ExtFlags & PEF_NOTIDS2) {
				fail = !fail;
			}
		}
	} else if (fail && IDSType2) {
		fail = !EffectQueue::match_ids(target, IDSType2, IDSValue2);
		if (ExtFlags & PEF_NOTIDS2) {
			fail = !fail;
		}
	}

	return fail;
}

// pst's Blade Storm has to hit like a weapon. It has a THAC0 of its own, but the luck of its caster counts.
bool Projectile::Missed(const Actor* target) const
{
	if (!THAC0) return false;

	const int roll = core->Roll(1, 20, 0);
	if (roll == 1 || roll == 20) return roll == 1;

	const Actor* caster = area->GetActorByGlobalID(Caster);
	const int luck = caster ? signed(caster->GetStat(IE_LUCK)) : 0;
	return roll + luck + target->AC.GetTotal() < THAC0;
}

void Projectile::Payload()
{
	if (Shake) {
		core->timer.SetScreenShake(Point(Shake, Shake), Shake);
		Shake = 0;
	}

	//allow area affecting projectile with a spell
	if (!(effects || !successSpell.IsEmpty() || (!Target && !failureSpell.IsEmpty()))) {
		return;
	}

	// PEF_CONTINUE never has a Target (LightningBolt)
	// if we were to try to get one we would end up damaging
	// either the caster, or the original target of the spell
	// which are probably both nowhere near the projectile at this point
	// all effects are applied as the projectile travels
	if (ExtFlags & PEF_CONTINUE) {
		effects = EffectQueue();
		return;
	}

	Actor* target;
	Scriptable* Owner;

	if (Target) {
		target = GetTarget();
	} else {
		//the target will be the original caster
		//in case of single point area target (dimension door)
		if (FakeTarget) {
			target = area->GetActorByGlobalID(FakeTarget);
			if (!target) {
				target = core->GetGame()->GetActorByGlobalID(FakeTarget);
			}
		} else {
			target = area->GetActorByGlobalID(Caster);
		}
	}

	if (!target) {
		effects = EffectQueue();
		return;
	}

	Owner = area->GetScriptableByGlobalID(Caster);
	if (!Owner) {
		Log(WARNING, "Projectile", "Payload: Caster not found, using target!");
		Owner = target;
	}
	// apply this spell on target when the projectile fails
	if (FailedIDS(target) || Missed(target)) {
		if (!failureSpell.IsEmpty()) {
			if (Target) {
				core->ApplySpell(failureSpell, target, Owner, Level);
			} else {
				// no Target, using the fake target as owner
				core->ApplySpellPoint(failureSpell, area, Destination, target, Level);
			}
		}
	} else {
		// apply this spell on the target when the projectile succeeds
		if (!successSpell.IsEmpty()) {
			core->ApplySpell(successSpell, target, Owner, Level);
		}

		if (ExtFlags & PEF_RGB) {
			target->SetColorMod(0xff, RGBModifier::ADD, ColorSpeed, RGB);
		}

		if (effects) {
			effects.SetOwner(Owner);
			EffectQueue projQueue;
			ProcessEffects(projQueue, Owner, target, true);
			projQueue.AddAllEffects(target, Destination);
		}
	}

	effects = EffectQueue();
}

// only add effects with two specific target modes like the original
// apply the rest, disregarding the projectile (fixes spwish30 applying too many times)
// we create new effects not to break repeating projectiles like web or cloudkill
void Projectile::ProcessEffects(EffectQueue& projQueue, Scriptable* owner, Actor* target, bool apply) const
{
	EffectQueue selfQueue;
	projQueue.SetOwner(owner);
	selfQueue.SetOwner(owner);
	auto fxIter = effects.GetFirstEffect();
	const Effect* fx = effects.GetNextEffect(fxIter);
	while (fx) {
		if (fx->Target != FX_TARGET_PRESET && fx->Target != FX_TARGET_ORIGINAL) {
			if (apply) {
				selfQueue.AddEffect(std::make_unique<Effect>(*fx));
			}
		} else {
			projQueue.AddEffect(std::make_unique<Effect>(*fx));
		}
		fx = effects.GetNextEffect(fxIter);
	}

	if (apply && selfQueue.GetEffectsCount()) {
		core->ApplyEffectQueue(&selfQueue, target, owner);
	}
}

void Projectile::ApplyDefault() const
{
	Actor* actor = area->GetActorByGlobalID(Caster);
	if (actor) {
		//name is the projectile's name
		//for simplicity, we apply a spell of the same name
		core->ApplySpell(projectileName, actor, actor, Level);
	}
}

void Projectile::StopSound()
{
	if (travelData.sound) {
		travelData.sound->Stop();
	}
}

void Projectile::UpdateSound()
{
	if (!(SFlags & PSF_SOUND2)) {
		StopSound();
	}
	if (!travelData.sound || !travelData.sound->IsPlaying()) {
		auto config = core->GetAudioSettings().ConfigPresetByChannel(SFXChannel::Missile, Pos);
		if (SFlags & PSF_LOOPING2) {
			config.loop = true;
		}

		travelData.sound = core->GetAudioPlayback().Play(ArrivalSound, config);
		SFlags |= PSF_SOUND2;
	}
}

//control the state change when the projectile reached its target
//possible actions: vanish, hover over point, explode
//depends on the area extension
//play explosion sound
ProjectileState Projectile::GetNextTravelState()
{
	if (Target) {
		const Actor* target = area->GetActorByGlobalID(Target);
		if (!target) {
			return ProjectileState::EXPIRED;
		}
	}

	if (state == ProjectileState::TRAVELLING && (ExtFlags & PEF_DELAY) && extensionDelay) {
		extensionDelay--;
		UpdateSound();
		return state;
	}

	//reached target, and explodes now
	if (Extension) {
		return EndTravel();
	}

	// there are no-effect projectiles, like missed arrows
	// Payload can redirect the projectile in case of projectile reflection
	if (state == ProjectileState::TRAVELLING) {
		if (ExtFlags & PEF_DEFSPELL) {
			ApplyDefault();
		}
		if (!ArrivalSound.IsEmpty()) StopSound();
		Payload();

		return ProjectileState::HIT;
	}

	// freeze on target, this is recommended only for child projectiles
	// as the projectile won't go away on its own
	if (ExtFlags & PEF_FREEZE && extensionDelay) {
		if (extensionDelay > 0) {
			extensionDelay--;
			UpdateSound();
		}

		return state;
	}

	if (state == ProjectileState::HIT && extensionDelay) {
		extensionDelay--;
		return state;
	}

	if (ExtFlags & PEF_FADE) {
		travelData.flags &= ~TravelData::PTF_TINT; // turn off area tint
		tint.a--;
		if (tint.a > 0) {
			return state;
		}
	}

	return EndTravel();
}

//Call this only if Extension exists!
int Projectile::CalculateExplosionCount() const
{
	int count = 0;
	const Actor* act = area->GetActorByGlobalID(Caster);
	if (act) {
		if (Extension->AFlags & PAF_LEV_MAGE) {
			count = static_cast<int>(act->GetMageLevel());
		} else if (Extension->AFlags & PAF_LEV_CLERIC) {
			count = static_cast<int>(act->GetClericLevel());
		}
	}

	if (!count) {
		count = std::max<int>(1, Extension->ExplosionCount);
	}
	return count;
}

ProjectileState Projectile::EndTravel()
{
	StopSound();
	UpdateSound();
	if (!Extension) {
		return ProjectileState::EXPIRED;
	}

	//this flag says that the explosion should occur only when triggered
	if (Extension->AFlags & PAF_TRIGGER) {
		return ProjectileState::AWAITING_TRIGGER;
	} else {
		return ProjectileState::EXPLODING;
	}
}

//Note: trails couldn't be higher than VVC, but this shouldn't be a problem
int Projectile::AddTrail(const ResRef& BAM, const ieByte* pal, const Point& place, bool smoke) const
{
	auto vef = gamedata->GetVEFObject(BAM, false);
	if (!vef) return 0;

	auto sca = vef->GetSingleObject();
	if (!sca) {
		return 0;
	}

	if (pal) {
		if (ExtFlags & PEF_TINT) {
			sca->Tint = GetTint(pal[0]);
			sca->Transparency |= BlitFlags::COLOR_MOD;
		} else {
			constexpr int shades = 12;
			for (int i = 0; i < 7; i++) {
				sca->SetPalette(pal[i], 4 + i * shades);
			}
		}
	}
	sca->SetOrientation(Orientation);
	sca->PlayOnce();
	if (smoke) {
		// the first cycle are large puffs, the second one small ones
		if (SmokeAnimID & 0xf) {
			sca->SetPhase(P_HOLD);
		} else if (sca->anims[P_ONSET]) {
			std::fill_n(sca->anims.begin() + P_HOLD * MAX_ORIENT, MAX_ORIENT, nullptr);
		}
		sca->Transparency |= IE_VVC_TRANSPARENT;
		sca->ZOffset = ZPos;
	} else {
		sca->SetBlend();
		// oddly, there's no visible difference in setting or not setting sca->ZOffset = ZPos
		// the heights are still fine even for the large dragon offsets
	}
	sca->SetPos(place);
	area->AddVVCell(std::move(vef));
	return sca->GetSequenceDuration(core->Time.defaultTicksPerSec);
}

// a few puffs along the way to the next place
void Projectile::AddSmoke(const Point& next) const
{
	constexpr int puffs = 3;
	for (int i = 0; i < puffs; ++i) {
		Point place = Pos;
		place.x += (next.x - Pos.x) * i / puffs + RAND(-3, 3);
		place.y += (next.y - Pos.y) * i / puffs + RAND(-3, 3);
		AddTrail(smokebam, SmokeGrad, place, true);
	}
}

ProjectileState Projectile::DoStep()
{
	if (pathcounter) {
		pathcounter--;
	} else {
		path.Clear();
	}

	//intro trailing, drawn only once at the beginning
	if (pathcounter == 0x7ffe) {
		for (size_t i = 0; i < travelData.trailSpeed.size(); i++) {
			if (!travelData.trailSpeed[i] && !travelData.trailBAM[i].IsEmpty()) {
				extensionDelay = AddTrail(travelData.trailBAM[i], (ExtFlags & PEF_TINT) ? Gradients : nullptr, Pos);
			}
		}
	}

	if (!path) {
		return GetNextTravelState();
	}

	if (Pos == Destination) {
		path.Clear();
		return GetNextTravelState();
	}

	for (size_t i = 0; i < travelData.trailSpeed.size(); i++) {
		if (travelData.trailSpeed[i] && !(pathcounter % travelData.trailSpeed[i])) {
			AddTrail(travelData.trailBAM[i], (ExtFlags & PEF_TINT) ? Gradients : nullptr, Pos);
		}
	}

	if (ExtFlags & PEF_LINE) {
		ProjectileState newState;

		if (Extension) {
			//transform into an explosive line
			newState = EndTravel();
		} else {
			if (!(ExtFlags & PEF_FREEZE) && travelData.anim[0]) {
				//switch to 'fading' phase
				SetDelay(100);
			}
			newState = GetNextTravelState();
		}
		//don't change position
		return newState;
	}

	// path shouldn't be calculated if Speed == 0, so this shouldn't be reached
	assert(Speed);
	// calculate delay between moves
	// good enough? Path has one node per px of distance and
	// we don't account for diagonals or perspective
	// ... but we slow it down manually any way
	static constexpr unsigned int slowDownFactor = 2; // TODO: empirical, shouldn't be needed!
	// rounding it to whole milliseconds would make speed 40 as fast as 60
	float_t timePerPx = std::max<float_t>(1, float_t(core->Time.Ticks2Ms(1)) / Speed);
	float_t timePerStep = slowDownFactor * timePerPx;
	tick_t time = GetMilliseconds();

	auto step = path.begin() + path.currentStep;
	auto start = step;
	auto last = --path.end();
	auto count = std::min<ptrdiff_t>(last - step, ptrdiff_t((time - timeStartStep) / timePerStep));
	step += count;
	timeStartStep += tick_t(std::lround(count * timePerStep));

	if (ExtFlags & PEF_CONTINUE) {
		// check for every step along the way
		// the test case is lightning bolt, its a long projectile,
		auto from = std::max(start, path.begin() + firstHit);
		if (from <= step) LineTarget(from, std::next(step));
	}

	SetOrientation(step->orient, false);
	//don't bug out on 0 smoke frequency like the original IE
	int smokePeriod = SmokeSpeed * (core->HasFeature(GFFlags::SPARSE_SMOKE) ? 2 : 1);
	if (travelData.flags & TravelData::PTF_SMOKE && smokePeriod && !(pathcounter % smokePeriod) && step != start && step != last) {
		AddSmoke(step->point);
	}
	Pos = step->point;
	path.currentStep = step - path.begin();

	if (travelData.sound) {
		travelData.sound->SetPosition(Pos);
	}

	if (step == last) {
		path.Clear();
		NewOrientation = Orientation;
		return GetNextTravelState();
	}

	if (SFlags & PSF_SPARKS) {
		drawSpark = 1;
	}

	float_t share = (time - timeStartStep) / timePerStep;
	auto next = std::next(step);
	Pos.x += int((next->point.x - Pos.x) * share);
	Pos.y += int((next->point.y - Pos.y) * share);

	return state;
}

void Projectile::SetCaster(ieDword caster, int level)
{
	Caster = caster;
	Level = level;
}

ieDword Projectile::GetCaster() const
{
	return Caster;
}

void Projectile::NextTarget(const Point& p)
{
	path.Clear();
	Destination = p;
	if (!Speed) {
		Pos = Destination;
		return;
	}
	NewOrientation = Orientation = GetOrient(Pos, Destination);

	//this hack ensures that the projectile will go away after its time
	//by the time it reaches this part, it was already expired, so Target
	//needs to be cleared.
	Point fakeDestination = Destination;
	if (ExtFlags & PEF_NO_TRAVEL) {
		Target = 0;
		Destination = Pos;
		return;
	} else if (ExtFlags & PEF_LINE && !Extension) {
		// reduce the distance by roughly a bam width to not overshoot as much
		// but only for single target scorchers (bg1 vs bg2)
		Point offset = OrientedOffset(Orientation, 48);
		fakeDestination -= offset;
	}

	int flags = (ExtFlags & PEF_BOUNCE) ? GL_REBOUND : GL_PASS;
	int stepping = (ExtFlags & PEF_LINE) ? Speed : 1;
	path = area->GetLinePath(Pos, fakeDestination, stepping, Orientation, flags);
}

void Projectile::SetTarget(const Point& p)
{
	Target = 0;
	firstHit = 0;
	if (!(ExtFlags & PEF_CONTINUE) || ExtFlags & PEF_LIMITPATH || p == Origin) {
		NextTarget(p);
		return;
	}

	// fly on to the end of the range
	float_t angle = AngleFromPoints(p, Origin);
	float_t distance = std::max<float_t>(Feet2Pixels(Range, angle), Distance(p, Origin));
	NextTarget(Point(Origin.x + distance * std::cos(angle), Origin.y + distance * std::sin(angle)));

	// bouncing lightning bolts spare everybody in front of the target, but not in the EEs
	if (!(ExtFlags & PEF_BOUNCE) || core->HasFeature(GFFlags::HAS_EE_EFFECTS)) return;
	auto nearer = [&p](const PathNode& a, const PathNode& b) { return SquaredDistance(a.point, p) < SquaredDistance(b.point, p); };
	firstHit = std::min_element(path.begin(), path.end(), nearer) - path.begin();
	// don't miss the target by a rounding error
	if (firstHit) firstHit--;
}

void Projectile::SetTarget(ieDword tar, bool fake)
{
	const Actor* target = nullptr;

	if (fake) {
		Target = 0;
		FakeTarget = tar;
		return;
	} else {
		Target = tar;
		target = area->GetActorByGlobalID(tar);
	}

	if (!target) {
		// clouds and the like stay once they have arrived
		bool arrived = state == ProjectileState::AWAITING_TRIGGER || state >= ProjectileState::EXPLODING;
		if (!arrived || ExtFlags & PEF_LINE) state = ProjectileState::EXPIRED;
		return;
	}

	if (ExtFlags & PEF_CONTINUE) {
		SetTarget(target->Pos);
	} else {
		//replan the path in case the target moved
		if (target->Pos != Destination) {
			NextTarget(target->Pos);
			return;
		}

		//replan the path in case the source moved (only for line projectiles)
		if (ExtFlags & PEF_LINE) {
			Actor* c = area->GetActorByGlobalID(Caster);
			if (!c) return;
			// the original forced the actor to always face the target even when moving
			// this avoids the line going through the caster when facing the opposite way
			// we're losing the race to the movement code, but at least this reorients at the end
			if (GetOrient(c->Pos, target->Pos) != c->GetOrientation()) {
				c->SetOrientation(c->Pos, target->Pos, false);
			}

			Point start = GetStartOffset(c);
			if (c->Pos != Pos - start) {
				Pos = c->Pos + start;
				NextTarget(target->Pos);
			}
		}
	}
}

void Projectile::MoveTo(Map* map, const Point& Des)
{
	area = map;
	Origin = Des;
	Pos = Des;
	// handle casting glow offset — start projectiles at its position
	// the original did this in the constructor, but we don't have caster info at that point yet
	// magic missile and other iterators are skipped, since each iteration spawns the next
	// and we'd apply the offset several times, changing the intended geometry
	if (Caster > 0 && !(ExtFlags & PEF_ITERATION)) {
		Pos += GetStartOffset(area->GetActorByGlobalID(Caster));
	}
	Destination = Des;
}

int Projectile::CalculateTargetFlag() const
{
	//if there are any, then change phase to exploding
	int flags = GA_NO_DEAD | GA_NO_UNSCHEDULED;
	bool checkingEA = false;

	if (Extension) {
		if (Extension->AFlags & PAF_NO_WALL) {
			flags |= GA_NO_LOS;
		}

		//projectiles don't affect dead/inanimate normally
		if (Extension->AFlags & PAF_INANIMATE) {
			flags &= ~GA_NO_DEAD;
		}

		//affect only enemies or allies
		switch (Extension->AFlags & PAF_TARGET) {
			case PAF_ENEMY:
				flags |= GA_NO_NEUTRAL | GA_NO_ALLY;
				break;
			case PAF_PARTY: //this doesn't exist in IE
				flags |= GA_NO_ENEMY;
				break;
			case PAF_TARGET:
				flags |= GA_NO_NEUTRAL | GA_NO_ENEMY;
				break;
			default:
				return flags;
		}
		if (Extension->AFlags & PAF_TARGET) {
			checkingEA = true;
		}

		//this is the only way to affect neutrals and enemies
		if (Extension->APFlags & APF_INVERT_TARGET) {
			flags ^= (GA_NO_ALLY | GA_NO_ENEMY);
		}
	}

	const Scriptable* caster = area->GetScriptableByGlobalID(Caster);
	const Actor* act = Scriptable::As<Actor>(caster);
	if (caster && (!checkingEA || (act && act->GetStat(IE_EA) < EA_GOODCUTOFF))) {
		return flags;
	}
	// iwd2 ar6050 has doors casting chain lightning :)
	// at the same time that's not correct for the rack in ar6101
	// let's say doors have no enemies, while infopoints do
	if (caster && caster->Type == ST_DOOR && checkingEA) {
		return flags;
	}
	// make everyone an enemy of neutrals
	if (act && checkingEA && act->GetStat(IE_EA) > EA_GOODCUTOFF && act->GetStat(IE_EA) < EA_EVILCUTOFF) {
		if ((Extension->AFlags & PAF_TARGET) == PAF_ENEMY) return GA_NO_NEUTRAL | (flags & GA_NO_LOS);
		if ((Extension->AFlags & PAF_TARGET) == PAF_TARGET) return GA_NO_ALLY | GA_NO_ENEMY | (flags & GA_NO_LOS);
	}

	return flags ^ (GA_NO_ALLY | GA_NO_ENEMY);
}

//get actors covered in area of trigger radius
ProjectileState Projectile::CheckTrigger(unsigned int radius)
{
	if (state == ProjectileState::AWAITING_TRIGGER) {
		//special trigger flag, explode only if the trigger animation has
		//passed a hardcoded sequence number
		if (Extension->AFlags & PAF_TRIGGER_D && travelData.anim[Orientation]) {
			int anim = travelData.anim[Orientation].GetCurrentFrameIndex();
			if (anim < 30) {
				return state;
			}
		}
	}

	// we can use the normal radius for all, since walls effectively use only half of it
	if (!(ExtFlags & PEF_WALL)) {
		radius /= 16;
	}
	std::vector<Actor*> actors = area->GetAllActorsInRadius(Pos, CalculateTargetFlag(), radius);
	bool overlap = false;
	if (ExtFlags & PEF_WALL) {
		for (const Actor* actor : actors) {
			if (Extension->wall.PointIn(actor->Pos)) {
				overlap = true;
				break;
			}
		}
	} else {
		overlap = !actors.empty();
	}
	if (overlap) {
		if (state == ProjectileState::AWAITING_TRIGGER) {
			// Extension->Delay is only the time between two explosions
			extensionDelay = (ExtFlags & PEF_WALL) ? 5 : 0;
			return ProjectileState::EXPLODING;
		}
	} else if (state == ProjectileState::EXPLODING && Extension->AFlags & PAF_DELAYED) {
		//the explosion is revoked
		return ProjectileState::AWAITING_TRIGGER;
	}

	return state;
}

void Projectile::SetEffectsCopy(const EffectQueue& eq, const Point& source)
{
	effects = eq;
	effects.ModifyAllEffectSources(source);
}

// in-line hits are throttled
bool Projectile::HasBeenHitRecently(ieDword targetID, uint32_t time) const
{
	// not relevant
	if (!(ExtFlags & (PEF_CONTINUE | PEF_LINE | PEF_WALL))) return false;

	auto targeted = lineTargets.find(targetID);
	if (targeted == lineTargets.end()) {
		// not hit
		return false;
	}
	// passes everybody only once
	if (ExtFlags & PEF_CONTINUE) return true;
	// hit recently?
	uint32_t threshold = targeted->second + Extension->Delay;
	if (ExtFlags & PEF_LINE) threshold -= Extension->Delay / 2;
	return threshold > time;
}

void Projectile::LineTarget()
{
	LineTarget(path.begin(), path.end());
}

void Projectile::LineTarget(Path::const_iterator beg, Path::const_iterator end)
{
	if (!effects) {
		return;
	}

	Actor* original = area->GetActorByGlobalID(Caster);
	int targetFlags = CalculateTargetFlag();
	uint32_t time = core->GetGame()->GameTime;
	auto iter = beg;

	do {
		auto first = iter;
		auto last = iter;
		int orient = first->orient;
		while (iter != end && iter->orient == orient) {
			last = iter;
			++iter;
		}

		const Point s = first->point;
		const Point d = last->point;
		Region bbox = Region::RegionFromPoints(s, d);
		// a level line has no height; the exact distance is checked below
		bbox.ExpandAllSides(Selectable::CircleSize2Radius(MAX_CIRCLESIZE) * 4);
		const std::vector<Actor*>& actors = area->GetActorsInRect(bbox, targetFlags);

		for (Actor* target : actors) {
			ieDword targetID = target->GetGlobalID();
			if (targetID == Caster) {
				continue;
			}
			if (HasBeenHitRecently(targetID, time)) continue;

			float_t t = 0.0;
			if (PersonalLineDistance(s, d, target, &t) > 1) {
				continue;
			}
			auto prev = std::prev(first);
			auto next = std::next(last);
			if (t < 0.0 && first != path.begin() && prev->orient == orient) {
				// skip; assume we've hit the target before
				continue;
			} else if (t > 1.0 && last != --path.end() && next->orient == orient) {
				// skip; assume we'll hit it after
				continue;
			}

			if (effects.CheckImmunity(target) <= 0) continue;

			EffectQueue eff = effects;
			eff.SetOwner(original);
			if (ExtFlags & PEF_RGB) {
				target->SetColorMod(0xff, RGBModifier::ADD, ColorSpeed, RGB);
			}

			eff.AddAllEffects(target, target->Pos);
			auto targeted = lineTargets.find(targetID);
			if (targeted != lineTargets.end()) {
				targeted->second = time;
			} else {
				lineTargets.emplace(targetID, time);
			}
		}
	} while (iter != end);
}

void ConeShape::SetupCone(ieWord width, orient_t orientation)
{
	// see Orientation.h for a nice visualization of the orientation directions
	// TODO: check if we can ignore this and use the angle between caster pos and target pos (are they still available here?)
	orient_t saneOrientation = GetMathyOrientation(orientation);
	// for cone angles (widths) bigger than 22.5 we will always have a range of values greater than 360
	// to normalize into [0,360] we use an orientation dependent factor that is then accounted for in later calculations
	minDeg = (saneOrientation * (720 / MAX_ORIENT) - width) / 2;
	if (minDeg < 0) {
		degOffset = -minDeg;
	} else if (minDeg + width > 360) {
		degOffset = -(minDeg - 360 + width);
	}
	minDeg += degOffset;
	maxDeg = minDeg + width;
}

bool Projectile::InCone(const Actor* actor, const ConeShape& cone) const
{
	// cone never affects the caster
	if (Caster == actor->GetGlobalID()) {
		return false;
	}
	float_t xDiff = actor->Pos.x - Pos.x;
	float_t yDiff = Pos.y - actor->Pos.y;
	int deg;

	// a dragon will definitely be easier to hit than a mouse
	// but nothing checks the personal space of possible targets in the original either #384
	if (yDiff) {
		// ensure [0,360] range: transform [-180,180] from atan2, but also take orientation correction factor into account
		deg = int(std::atan2(yDiff, xDiff) * 180 / M_PI);
		deg = ((deg % 360) + 360 + cone.degOffset) % 360;
	} else if (xDiff < 0) {
		deg = 180;
	} else {
		deg = 0;
	}

	// not in the right sector of circle
	if (cone.minDeg > deg || cone.maxDeg < deg) {
		return false;
	}
	return true;
}

// walls have oriented rectangular targeting, centered around the casting point
// area effect: Trap Size (TriggerRadius) = Parallel Length, Explosion Size (ExplosionRadius) = Perpendicular Length
void Projectile::SetupWall() const
{
	// find the vertices
	std::vector<Point> verts;
	float_t h = Extension->ExplosionRadius / 2.0;
	float_t w = Extension->TriggerRadius / 2.0;
	// the -1 factor compensates for the inverted y axis
	float_t baseAngle = GetMathyOrientation(Orientation) * -22.5 * M_PI / 180.0;
	float_t cosinus = std::cos(baseAngle);
	float_t sinus = std::sin(baseAngle);
	constexpr float_t isoFactor = 0.75;
	// empirical factor for better match between bam and aoe
	float_t yCorrection = projectileName == "wofire" ? -20.0 * std::abs(cosinus) : 0;

	// A
	int xOffset = static_cast<int>(w * cosinus + h * sinus);
	int yOffset = static_cast<int>((w * sinus - h * cosinus) * isoFactor + yCorrection);
	verts.emplace_back(Pos.x + xOffset, Pos.y + yOffset);
	// B
	xOffset = static_cast<int>(w * cosinus - h * sinus);
	yOffset = static_cast<int>((w * sinus + h * cosinus) * isoFactor + yCorrection);
	verts.emplace_back(Pos.x + xOffset, Pos.y + yOffset);
	// C
	xOffset = static_cast<int>(-w * cosinus - h * sinus);
	yOffset = static_cast<int>((-w * sinus + h * cosinus) * isoFactor + yCorrection);
	verts.emplace_back(Pos.x + xOffset, Pos.y + yOffset);
	// D
	xOffset = static_cast<int>(-w * cosinus + h * sinus);
	yOffset = static_cast<int>((-w * sinus - h * cosinus) * isoFactor + yCorrection);
	verts.emplace_back(Pos.x + xOffset, Pos.y + yOffset);

	// construct the polygon for hit-testing
	Gem_Polygon newWall { std::move(verts) };
	Extension->wall = std::move(newWall);
}

//secondary projectiles target all in the explosion radius
void Projectile::SecondaryTarget()
{
	//fail will become true if the projectile utterly failed to find a target
	//if the spell was already applied on explosion, ignore this
	bool fail = !!(Extension->APFlags & APF_SPELLFAIL) && !(ExtFlags & PEF_DEFSPELL);

	// the AOE (area of effect) is cone shaped
	ConeShape cone;
	if (Extension->AFlags & PAF_CONE) {
		cone.SetupCone(Extension->ConeWidth, Orientation);
	}

	if (Extension->DiceCount) {
		//precalculate the maximum affected target count in case of PAF_AFFECT_ONE
		extensionTargetCount = core->Roll(Extension->DiceCount, Extension->DiceSize, 0);
	} else {
		//this is the default case (for original engine)
		extensionTargetCount = 1;
	}

	Scriptable* owner = area->GetScriptableByGlobalID(Caster);
	int radius = Extension->ExplosionRadius / 16;
	// with 8 we capture more candidates to avoid potentially big rounding errors with small values
	if (ExtFlags & PEF_WALL) radius = std::max(Extension->ExplosionRadius, Extension->TriggerRadius) / 8;
	std::vector<Actor*> actors = area->GetAllActorsInRadius(Pos, CalculateTargetFlag(), radius);
	bool first = true;
	uint32_t time = core->GetGame()->GameTime;
	for (const Actor* actor : actors) {
		ieDword targetID = actor->GetGlobalID();

		//this flag is actually about ignoring the caster (who is at the center)
		// the bg2 divine "find traps" spell has both set and fx_find_traps is expected to run on the caster
		if ((SFlags & PSF_IGNORE_CENTER) && Caster == targetID && !(Extension->AFlags & PAF_INANIMATE)) {
			continue;
		}

		//IDS targeting for area projectiles
		if (FailedIDS(actor) || Missed(actor)) {
			continue;
		}

		// explosions don't reach ankhegs in their tunnels
		if (actor->IsUnderground()) {
			continue;
		}

		// whoever has more levels than are left is spared and doesn't count
		if (Extension->AFlags & PAF_AFFECT_ONE && Extension->APFlags & APF_COUNT_HD && int(actor->GetXPLevel(true)) > extensionTargetCount) {
			continue;
		}

		if (Extension->AFlags & PAF_CONE && !InCone(actor, cone)) {
			continue;
		}

		if (ExtFlags & PEF_WALL) {
			// extensionExplosionCount was perhaps used as a limiter in a per-actor fashion
			// for walls it helps define the duration, so there's no need for that
			// however since we do check more often, keep it above 0, so the projectile doesn't expire prematurely
			extensionExplosionCount++;

			if (!Extension->wall.PointIn(actor->Pos)) { // perhaps should use IntersectsRect for big actors
				continue;
			}

			if (HasBeenHitRecently(targetID, time)) {
				continue;
			}

			// now we know it's a hit
			auto targeted = lineTargets.find(targetID);
			if (targeted != lineTargets.end()) {
				targeted->second = time;
			} else {
				lineTargets.emplace(targetID, time);
			}
		}

		auto pro = server->GetProjectileByIndex(Extension->ExplProjIdx);
		// also copy speed, so visuals match the payload for slow moving projectiles like the bg2 cone of cold
		pro->Speed = Speed;
		// run special targeting modes on one child only, so target-all and similar don't run payload too often
		EffectQueue projQueue;
		ProcessEffects(projQueue, owner, nullptr, first);
		pro->SetEffectsCopy(projQueue, Pos);
		first = false;

		//copy the additional effects reference to the child projectile
		//but only when there is a spell to copy
		if (!successSpell.IsEmpty()) {
			pro->successSpell = successSpell;
		}
		pro->SetCaster(Caster, Level);
		//this is needed to apply the success spell on the center point
		pro->MoveTo(area, Pos);
		pro->SetTarget(Pos);
		//TODO:actually some of the splash projectiles are a good example of faketarget
		//projectiles (that don't follow the target, but still hit)
		area->AddProjectile(std::move(pro), Pos, targetID, false);
		fail = false;

		//we already got one target affected in the AOE, this flag says
		//that was enough (the GemRB extension can repeat this a random time (x d y)
		if (Extension->AFlags & PAF_AFFECT_ONE) {
			//if target counting is per HD and this target is an actor, use the xp level field
			//otherwise count it as one
			if (Extension->APFlags & APF_COUNT_HD) {
				extensionTargetCount -= actor->GetXPLevel(true);
			} else {
				extensionTargetCount--;
			}
			if (extensionTargetCount <= 0) {
				break;
			}
		}
	}

	//In case of utter failure, apply a spell of the same name on the caster
	//this feature is used by SCHARGE, PRTL_OP and PRTL_CL in the HoW pack
	if (fail) {
		ApplyDefault();
	}
}

void Projectile::Update()
{
	if (state == ProjectileState::EXPIRED) {
		return;
	}

	if (state == ProjectileState::NEW) {
		Setup();
		state = ProjectileState::TRAVELLING;
		return;
	}

	int pause = core->IsFreezed();
	if (pause) {
		return;
	}

	Game* game = core->GetGame();
	if (game && game->IsTimestopActive() && !(travelData.flags & TravelData::PTF_TIMELESS)) {
		return;
	}

	if (game && ExtFlags & PEF_STILL) game->StopAllAction(game->GameTime + core->Time.defaultTicksPerSec);

	// recreate path if target has moved
	if (Target) {
		SetTarget(Target, false);
	}

	switch (state) {
		case ProjectileState::TRAVELLING:
		case ProjectileState::HIT:
			state = DoStep();
			if (StayTime) UpdateStay();
			break;
		case ProjectileState::AWAITING_TRIGGER:
			state = CheckTrigger(Extension->TriggerRadius);
			break;
		case ProjectileState::EXPLODING:
		case ProjectileState::EXPLODING_AGAIN:
			state = CheckTrigger(Extension->TriggerRadius);

			// may have been revoked
			if (state == ProjectileState::EXPLODING || state == ProjectileState::EXPLODING_AGAIN) {
				state = GetNextExplosionState();
			}
			break;
		case ProjectileState::BURNING_DOWN:
			UpdateChildren();
			if (children.empty()) {
				state = ProjectileState::EXPIRED;
			}
			break;
		default:
			break;
	}
}

bool Projectile::IsStillIntact() const
{
	return state != ProjectileState::EXPIRED;
}

Region Projectile::DrawingRegion(const Region& viewPort) const
{
	// adjust position for magic missile and the like
	Point pos = Pos;
	if (bend && state == ProjectileState::TRAVELLING && Origin != Destination) {
		pos -= viewPort.origin;
		BendPosition(pos);
		pos += viewPort.origin;
	}
	Region r(pos, Size());
	r.y -= ZPos;

	for (const auto& child : children) {
		r.ExpandToRegion(child.DrawingRegion(viewPort));
	}

	orient_t face = GetOrientation();
	const Animation& travel = travelData.anim[face];
	if (travel) {
		Region r2 = travel.animArea;
		r2.origin += Pos;
		r.ExpandToRegion(r2);
		// NOTE: fireball: small part of the ball and spread can still be out of the final region
		// perhaps we need to account for the BAM center coordinates again?
		// we reuse `travel` for both animations and assuming they're at the same height
	}
	const Animation& shadow = shadowAnim[face];
	if (shadow) {
		Region r2 = shadow.animArea;
		r2.origin += Pos;
		r2.y += ZPos; // always on the ground
		r.ExpandToRegion(r2);
	}
	// we can ignore BAMRes1, BAMRes2, Extension->Spread: used only to create the above two
	// same for TrailBAMs, smokebam, Extension->VVCRes: used to create standalone VVCs

	if (light) {
		Region lightArea = light->Frame;
		lightArea.origin += Pos;
		lightArea.y += ZPos; // always on the ground
		r.ExpandToRegion(lightArea);
	}

	return r;
}

void Projectile::Draw(const Region& viewport, BlitFlags flags)
{
	// reuse this when implementing aoe preview ('Game Options' 'Show AOE')
	if (ExtFlags & PEF_WALL && InDebugMode(DebugMode::PROJECTILES)) {
		Point origin = Extension->wall.BBox.origin - viewport.origin;
		VideoDriver->DrawPolygon(&Extension->wall, origin, ColorRed, false);
	}
	switch (state) {
		case ProjectileState::AWAITING_TRIGGER:
		case ProjectileState::EXPLODING:
		case ProjectileState::EXPLODING_AGAIN:
			//This extension flag is to enable the travel projectile at
			//trigger/explosion time
			if (Extension->AFlags & PAF_VISIBLE) {
				DrawTravel(viewport, flags);
			}

			if (state == ProjectileState::EXPLODING || state == ProjectileState::EXPLODING_AGAIN) {
				DrawChildren(viewport, flags);
			}
			return;
		case ProjectileState::TRAVELLING:
		case ProjectileState::HIT:
			//There is no Extension for simple traveling projectiles!
			DrawTravel(viewport, flags);
			return;
		case ProjectileState::BURNING_DOWN:
			DrawChildren(viewport, flags);
			return;
		default:
			return;
	}
}

void Projectile::UpdateChildren()
{
	// webs vanish and grow again one by one
	constexpr int lifetime = 80;
	constexpr int absence = 45;
	bool regrow = Extension->APFlags & APF_PLAYONCE && !(Extension->APFlags & APF_CYCLE);
	size_t missing = 0;
	const bool over = Extension->APFlags & APF_WANDER && core->GetGame()->GameTime >= duration;

	for (auto it = children.begin(); it != children.end();) {
		if (it->onset > 0) {
			it->onset--;
			// the explosion hasn't reached its place yet
			if (it->state == ProjectileState::NEW) {
				++it;
				continue;
			}
		} else if (it->state == ProjectileState::NEW) {
			SetupChild(*it);
		} else if (regrow && it->ExtFlags & PEF_FREEZE && RAND(1, lifetime) == 1) {
			it->onset = RAND(1, absence);
			for (auto& anim : it->travelData.anim) {
				anim.SetFrame(0);
			}
		}
		it->Update();
		if (Extension->APFlags & APF_FALL) {
			it->UpdateFall(Extension->Delay - it->extensionDelay);
		}
		if (over) it->Withdraw();
		if (it->IsStillIntact()) {
			++it;
		} else {
			if (it->ExtFlags & PEF_FREEZE) missing++;
			it = children.erase(it);
		}
	}

	// there is always the same number of clouds or falling ice
	if (Extension->APFlags & APF_WANDER && core->GetGame()->GameTime < duration) {
		for (size_t i = 0; i < missing; ++i) {
			SpawnChild(Extension->Spread, i, missing, Extension->APFlags, true);
		}
	}
}

// a lasting spell is over: pieces that have just grown shrink again, the others play to their end
void Projectile::Withdraw()
{
	Animation& picture = travelData.anim[Orientation];
	if (!picture || picture.playReversed) return;

	const int age = int(picture.GetFrameCount()) - extensionDelay;
	if (age < 0 || age >= extensionDelay) return;
	for (auto& anim : travelData.anim) {
		if (!anim) continue;
		anim.playReversed = true;
		anim.SetFrame(std::max(0, extensionDelay - 1));
	}
	extensionDelay = age;
}

void Projectile::DrawChildren(const Region& vp, BlitFlags flags)
{
	for (auto& child : children) {
		// it will appear later
		if (child.onset || child.state == ProjectileState::NEW) continue;

		// regardless of the state, always use this draw method
		child.DrawTravel(vp, flags);
	}
}

void Projectile::SpawnFragment(Point& dest) const
{
	auto pro = server->GetProjectileByIndex(Extension->FragProjIdx);
	if (pro) {
		pro->SetCaster(Caster, Level);
		if (pro->ExtFlags & PEF_RANDOM) {
			dest.x += RAND(-Extension->tileCoord.x / 2, Extension->tileCoord.x / 2);
			dest.y += RAND(-Extension->tileCoord.y / 2, Extension->tileCoord.y / 2);
		}
		area->AddProjectile(std::move(pro), dest, dest);
	}
}

void Projectile::SpawnFragments(const Holder<ProjectileExtension>& extension) const
{
	int radius = extension->ExplosionRadius;

	for (int i = -radius; i < radius; i += extension->tileCoord.x) {
		for (int j = -radius; j < radius; j += extension->tileCoord.y) {
			if (i * i + j * j < radius * radius) {
				Point p(Pos.x + i, Pos.y + j);
				SpawnFragment(p);
			}
		}
	}
}

void Projectile::InitExplodingPhase1() const
{
	core->GetAudioPlayback().Play(Extension->SoundRes, AudioPreset::Spatial, SFXChannel::Missile, Pos);

	// pieces fly in all directions, eg. bones
	if (Extension->AFlags & PAF_FRAGMENT) {
		area->Sparkle(0, Extension->ExplColor, SPARKLE_EXPLOSION, Pos, Extension->FragAnimID, ZPos);
	}

	// play VVC in center
	if (!(Extension->AFlags & PAF_VVC)) {
		return;
	}

	auto vef = gamedata->GetVEFObject(Extension->VVCRes, false);
	if (!vef) return;

	ScriptedAnimation* vvc = vef->GetSingleObject();
	if (!vvc) return;

	if (Extension->APFlags & APF_VVCPAL) {
		// if the palette is used as tint (as opposed to clown colorset) tint the vvc
		if (Extension->APFlags & APF_TINT) {
			vvc->Tint = GetTint(Extension->ExplColor);
			vvc->Transparency |= BlitFlags::COLOR_MOD;
		} else {
			vvc->SetPalette(Extension->ExplColor);
		}
	}

	// if the trail oriented, then the center is oriented too
	if (ExtFlags & PEF_TRAIL) {
		vvc->SetOrientation(Orientation);
	}

	if (Extension->APFlags & APF_RINGS) {
		// a bit faster than the usual 15 frames per second
		vvc->FrameRate = 20;
		for (const auto& anim : vvc->anims) {
			if (anim) anim->fps = vvc->FrameRate;
		}
	}

	vvc->SetPos(Pos);
	// iwdee provides some womoon.vvc; if it doesn't work, perhaps limit the following modifications to only bam vefs
	if (ExtFlags & PEF_WALL) {
		vvc->SetDefaultDuration(duration - core->GetGame()->GameTime);
		vvc->SetSound(P_HOLD, Extension->AreaSound);
	} else {
		vvc->PlayOnce();
	}

	if (Extension->APFlags & APF_RINGS && Extension->SpreadOpacity) {
		// it lies on the ground and fades out
		vvc->SetFade(Extension->SpreadOpacity, 4);
		vvc->MoveBehind();
	} else if (!(Extension->APFlags & APF_OPAQUE)) {
		vvc->SetBlend();
	}
	area->AddVVCell(std::move(vef));

	// bg2 comet has the explosion split into two vvcs, with just a starting cycle difference
	// until we actually need two vvc fields in the extension, let's just hack around it
	if (Extension->VVCRes == "SPCOMEX1") {
		auto secondVVC = gamedata->GetScriptedAnimation("SPCOMEX2", false);
		if (secondVVC) {
			secondVVC->SetPos(Pos);
			secondVVC->PlayOnce();
			secondVVC->SetBlend();
			area->AddVVCell(std::move(secondVVC));
		}
	}
}

void Projectile::SetupChild(Projectile& child) const
{
	child.Update();

	if (Extension->APFlags & APF_FALL) {
		auto af = gamedata->GetFactoryResourceAs<const AnimationFactory>(child.BAMRes1, IE_BAM_CLASS_ID);
		child.Aim = 3;
		if (af) child.travelData.anim = child.CreateCompositeAnimation(*af, 0);
	}

	if (Extension->SpreadOpacity) {
		child.GetPaletteCopy(child.travelData.anim, child.palette);
		if (child.palette) child.palette->SetOpacity(Extension->SpreadOpacity);
	}

	// currently needed by bg2/how Web (less obvious in bg1), but not by the ring that runs to the edge
	// the original hardcoded a cycle switch to 1 or 2 at random when reaching the end, which results in the same frame
	bool ring = Extension->APFlags & APF_FILL && !(child.ExtFlags & PEF_FREEZE);
	if (child.travelData.anim[0] && Extension->APFlags & APF_PLAYONCE && !ring) {
		// set on all orients while we don't force one for single-orientation animations (see CreateOrientedAnimations)
		for (auto& anim : child.travelData.anim) {
			anim.flags |= Animation::Flags::Once;
		}
	}

	// without a duration they stay for as long as their animation takes, eg. stars
	if (child.ExtFlags & PEF_FREEZE && !child.extensionDelay) {
		child.SetDelay(int(child.travelData.anim[child.Orientation].GetFrameCount()));
	}
}

// eg. blade barriers rise (first cycle), turn for a while (second cycle) and sink again (third cycle)
void Projectile::UpdateStay()
{
	int phase = 1;
	if (StayTime - extensionDelay < int(travelData.anim[0].GetFrameCount())) {
		phase = 0;
	} else if (extensionDelay <= int(travelData.anim[2].GetFrameCount())) {
		phase = 2;
	}
	if (phase == Orientation) return;
	SetOrientation(orient_t(phase), false);
	travelData.anim[phase].SetFrame(0);
}

// eg. ice and meteors appear in the air (first cycle), fall down (second cycle) and hit the ground (third cycle)
void Projectile::UpdateFall(int age)
{
	constexpr int height = 200;
	constexpr int speed = 20;
	constexpr int period = 50; // with a short break at the end

	int step = age % period;
	int onset = int(travelData.anim[0].GetFrameCount());
	int fall = height / speed;
	int phase = 0;
	ZPos = height;
	if (step >= onset + fall) {
		phase = 2;
		step -= onset + fall;
		ZPos = 0;
	} else if (step >= onset) {
		phase = 1;
		step -= onset;
		ZPos = height - step * speed;
	}
	// there is no fourth cycle, so nothing is drawn during the break
	if (step >= int(travelData.anim[phase].GetFrameCount())) phase = 3;
	SetOrientation(orient_t(phase), false);
	travelData.anim[phase].SetFrame(step);
}

void Projectile::SpawnChild(const ResRef& bam, size_t idx, size_t count, int apFlags, bool firstExplosion)
{
	// create a custom projectile with single traveling effect
	auto pro = server->CreateDefaultProjectile((unsigned int) ~0);
	// not setting Caster, so we target the ground (ZPos 0)
	pro->SFlags &= ~PSF_FLYING;
	pro->BAMRes1 = bam;
	pro->SetEffects(EffectQueue());

	if (ExtFlags & PEF_TRAIL) {
		pro->Aim = Aim;
	}
	// bg2 cone of cold of course has Aim set to "don't orient" ...
	// perhaps all PAF_CONE should take Aim into account?
	if (bam == "SPCCOLDL") pro->Aim = 5;
	// the flames of a fireball grow while they fly, there are pictures for every direction
	bool flames = bam == "SPFLAMES" || bam == "SPRDRASI";
	if (flames) pro->Aim = 9;

	// calculate the child projectile's target point, it is either
	// a perimeter or an inside point of the explosion area,
	// an ellipse like the area that is affected (see Feet2Pixels)
	int rad = Extension->ExplosionRadius;
	// eg. stars, ice and meteors come down when the explosion passes, see UpdateChildren
	bool falling = apFlags & APF_FILL && (apFlags & (APF_FALL | APF_WANDER) || !Extension->Delay);
	if (apFlags & APF_FILL) {
		if (apFlags & APF_EDGE && RAND(0, 1)) {
			rad = RAND(rad * 6 / 7, rad * 24 / 25);
		} else if (apFlags & APF_EDGE || falling) {
			rad = int(std::sqrt(RAND(1, rad * rad)));
		} else {
			rad = RAND(1, rad);
		}
		// they fly to their place in whole steps
		if (apFlags & APF_WANDER) rad = std::min(rad + 19, Extension->ExplosionRadius - 1) / 20 * 20;
	}
	int max = 360;
	int add = 0;
	bool isCone = (Extension->AFlags & PAF_CONE) != 0;
	if (isCone) {
		max = Extension->ConeWidth;
		add = (Orientation * 45 - max) / 2;
	}
	if (!max) max = 90;
	float_t degree = add;
	if (isCone || apFlags & APF_FILL) {
		degree += RAND(1, max);
	} else if (apFlags & APF_STAGGER) {
		// each one fills a gap in the ring (golden ratio)
		degree += max * std::fmod(idx * 0.618034, 1);
	} else {
		// a closed ring
		degree += float_t(max * idx) / count;
	}
	degree *= M_PI / 180;
	const auto offset = [degree](int distance) {
		return Point(int(-distance * std::sin(degree)), int(distance * std::cos(degree) * 3 / 4));
	};

	// not all pieces start at the same time
	int lead = 0;
	int speed = Speed;
	if (apFlags & APF_SLOW) speed = std::min(speed, 20);
	if (apFlags & APF_STAGGER && Speed) {
		// they appear one after the other on the way to the edge
		float_t share = float_t(idx) / count;
		lead = int(rad * (isCone ? 0.25 + 0.58 * share : 0.33 + 0.67 * share));
		pro->onset = lead / Speed;
		if (isCone) {
			// each has its own speed, but all vanish together
			speed = RAND(Speed / 2, Speed * 4 / 3);
			rad = lead + (rad - lead) * speed / Speed;
		} else {
			// about half of them are a step behind
			lead = (pro->onset - RAND(0, 1)) * Speed;
		}
	} else if (isCone && !(apFlags & APF_FILL)) {
		lead = RAND(0, std::min(100, rad));
	}
	Point start = Pos + offset(lead);
	Point newdest = Destination + offset(rad);

	// these fields and flags are always inherited by all children
	pro->Speed = speed;
	pro->ExtFlags = ExtFlags & (PEF_HALFTRANS | PEF_CYCLE | PEF_RGB);
	pro->RGB = RGB;
	pro->ColorSpeed = ColorSpeed;

	if (apFlags & APF_FILL) {
		// a bit of difference in case crowding is needed
		// make this a separate flag if speed difference
		// is not always wanted
		pro->Speed -= RAND(0, 7);

		int delay = falling ? 0 : Extension->Delay * extensionExplosionCount;
		if (apFlags & APF_BOTH && delay && !(apFlags & APF_PLAYONCE)) {
			delay = RAND(0, delay - 1);
		}
		// this needs to be commented out for ToB horrid wilting
		//if(ExtFlags&PEF_FREEZE) {
		if (!(apFlags & APF_WANDER)) delay += Extension->Delay;
		//}
		int pace = std::max(1, speed);
		if (apFlags & APF_RETREAT && (!extensionExplosionCount || apFlags & APF_PLAYONCE)) {
			// the last ones vanish one after the other, starting at the edge
			int wayBack = (Extension->ExplosionRadius - rad) / pace;
			// a single explosion (eg. bg1 fireballs) turns back right away
			if (firstExplosion && !extensionExplosionCount) delay = wayBack + 1;
			delay += wayBack;
		}
		pro->SetDelay(delay);
		// they appear when the explosion passes
		if (apFlags & APF_SCATTER && firstExplosion) pro->onset = rad / pace;
		// there are always equally many, so later ones start at once
		if (apFlags & APF_WANDER) pro->onset = duration ? 0 : rad / 20;
		if (apFlags & APF_CYCLE) pro->ExtFlags |= PEF_CYCLE;
	}

	if (apFlags & APF_FILL) { // add another bit if it turns out we need more control
		if (firstExplosion) {
			childLocations.push_back(newdest);
		} else {
			newdest = childLocations[idx];
		}
	}

	if (apFlags & APF_SCATTER) {
		pro->MoveTo(area, newdest);
	} else {
		pro->MoveTo(area, start);
	}
	pro->SetTarget(newdest);
	unsigned int distance = Distance(Destination, newdest);
	if (distance && !(apFlags & APF_FILL)) {
		// speeds are horizontal, reaching the edge above or below takes as long as at the sides
		size_t size = pro->path.Size();
		size_t steps = size * rad / distance;
		std::vector<PathNode> nodes(steps);
		for (size_t i = 0; i < steps; ++i) {
			nodes[i] = pro->path.GetStep(i * size / steps);
		}
		pro->path.nodes = std::move(nodes);
	}

	// sets up the gradient color for the explosion animation
	if (apFlags & (APF_PALETTE | APF_TINT)) {
		pro->SetGradient(Extension->ExplColor, !(apFlags & APF_PALETTE));
	}
	if (!Extension->SpreadOpacity && !(apFlags & APF_OPAQUE)) {
		pro->travelData.flags |= TravelData::PTF_TRANS;
	}
	if (!flames && !falling && (!(ExtFlags & PEF_CYCLE) || (ExtFlags & PEF_RANDOM))) {
		pro->ExtFlags |= PEF_RANDOM;
	}

	if (flames) {
		// they share the animations, mirroring them for all directions takes too long to do it for each
		pro->travelData.anim = idx ? children.back().travelData.anim : pro->CreateAnimations(bam, pro->Seq1);
	}
	if (!pro->onset) SetupChild(*pro);

	children.push_back(std::move(*pro));
}

void Projectile::SpawnRing(int radius)
{
	int pieces = Extension->SpreadCount;
	for (int i = 0; i < pieces; ++i) {
		auto pro = server->CreateDefaultProjectile((unsigned int) ~0);
		pro->BAMRes1 = Extension->Spread;
		pro->SetEffects(EffectQueue());
		// one cycle for each direction from south over west to north, the east is mirrored
		pro->Seq1 = ieByte(std::min(i, pieces - i));
		pro->SetDelay(Extension->Delay + 1);
		pro->SFlags &= ~PSF_FLYING;

		float_t angle = 2 * M_PI * i / pieces;
		Point pos = Pos + Point(int(std::lround(-radius * std::sin(angle))), int(std::lround(radius * std::cos(angle) * 3 / 4)));
		pro->MoveTo(area, pos);
		pro->SetTarget(pos);
		pro->Update();

		Animation& anim = pro->travelData.anim[pro->Orientation];
		if (!anim) return;
		if (pro->Seq1 != i) anim.MirrorAnimation(BlitFlags::MIRRORX);
		// it is over when the next ring appears
		anim.flags |= Animation::Flags::Once;
		anim.fps = float(anim.GetFrameCount() * core->Time.defaultTicksPerSec) / (Extension->Delay + 1);
		children.push_back(std::move(*pro));
	}
}

// the cones of bg1 are made of rows with 1, 2, 3 ... copies of the animation side by side
void Projectile::SpawnConeTiles()
{
	int size = Extension->tileCoord.x;
	int rows = std::max(1, Extension->ExplosionRadius / size);
	const auto alongEdge = [size](int orientation, int steps) {
		float_t angle = orientation * M_PI / 8;
		return Point(int(-size * steps * std::sin(angle)), int(size * steps * std::cos(angle)));
	};

	for (int row = 0; row < rows; ++row) {
		for (int tile = 0; tile <= row; ++tile) {
			auto pro = server->CreateDefaultProjectile((unsigned int) ~0);
			pro->BAMRes1 = Extension->Spread;
			pro->SetEffects(EffectQueue());
			pro->Aim = Aim;
			pro->SetDelay(Extension->Delay);
			if (Extension->APFlags & APF_PALETTE) {
				pro->SetGradient(Extension->ExplColor, false);
			}
			if (!(Extension->APFlags & APF_OPAQUE)) {
				pro->travelData.flags |= TravelData::PTF_TRANS;
			}

			Point pos = Pos + alongEdge(Orientation - 1, row - tile) + alongEdge(Orientation + 1, tile);
			pro->MoveTo(area, pos);
			pro->SetTarget(pos);
			pro->Orientation = pro->NewOrientation = Orientation;
			// at the height of the hands
			pro->SFlags &= ~PSF_FLYING;
			pro->SetCaster(Caster, Level);
			pro->Update();
			children.push_back(std::move(*pro));
		}
	}
}

void Projectile::SpawnChildren()
{
	// returns if the explosion animation is fake coloured

	int apFlags = Extension->APFlags;
	bool isCone = (Extension->AFlags & PAF_CONE) != 0;
	if (isCone && apFlags & APF_TILED) {
		SpawnConeTiles();
		return;
	}

	// zero cone width means single line area of effect
	size_t childCount = 1;
	size_t ringCount = 1;
	if (!isCone || Extension->ConeWidth) {
		childCount = (Extension->ExplosionRadius + 15) / 16;
		ringCount = childCount;
		// more sprites if the whole area needs to be filled
		if (apFlags & APF_FILL) childCount *= 2;
		if (apFlags & APF_SPREAD) childCount *= 2;
		if (apFlags & APF_BOTH) childCount /= 2; //intentionally decreases
		if (apFlags & APF_MORE) {
			childCount *= 2;
			ringCount *= 3;
		}
		// eg. ten clouds, but the ice differs from storm to storm
		if (apFlags & APF_WANDER) {
			childCount = Extension->SpreadCount ? Extension->SpreadCount + RAND<int>(0, Extension->SpreadExtra) : core->Roll(2, 6, 4);
		}
	}

	// expire children, so they don't accumulate
	// good for web, holy blight, horrid wilting and more
	bool firstExplosion = true;
	if (apFlags & APF_FILL) {
		// webs are still there, and new clouds appear on their own
		if (apFlags & (APF_PLAYONCE | APF_WANDER) && !children.empty()) return;
		children.clear();
		if (childLocations.size() == childCount && !(apFlags & APF_FALL)) {
			firstExplosion = false;
			// eg. web and storm of vengeance shouldn't explode outward in subsequent applications
			apFlags |= APF_SCATTER;
		} else {
			childLocations.clear();
		}
	}

	for (size_t i = 0; i < childCount; ++i) {
		SpawnChild(Extension->Spread, i, childCount, apFlags, firstExplosion);
	}

	// a ring of the other animation runs from the center to the edge, where it vanishes
	if (apFlags & APF_FILL && apFlags & APF_BOTH && Extension->Secondary && firstExplosion) {
		int ringFlags = apFlags & ~(APF_FILL | APF_SCATTER | APF_PLAYONCE);
		for (size_t i = 0; i < ringCount; ++i) {
			SpawnChild(Extension->Secondary, i, ringCount, ringFlags, firstExplosion);
		}
	}
}

ProjectileState Projectile::GetNextExplosionState()
{
	if (!Extension) {
		return ProjectileState::EXPIRED;
	}

	StopSound();
	UpdateChildren();

	// delay explosion, it could even be revoked with PAF_DELAYED (see skull trap)
	if (extensionDelay) {
		extensionDelay--;
		// proper scorchers hit at the start then have a delayed hit at the end
		// but also anyone else that walks into them gets hit once or twice if unlucky
		// this enables use in a fanning motion/AOE if the caster can move (bg2, not HoW)
		// slightly throttle calls for efficiency
		if (ExtFlags & PEF_LINE && core->GetGame()->GameTime % 5 == 0) {
			LineTarget();
		}
		return state;
	}

	//0 and 1 have the same effect (1 explosion)
	if (extensionExplosionCount) {
		extensionExplosionCount--;
	}

	//Line targets are actors between source and destination point
	if (ExtFlags & PEF_LINE) {
		if (Target) {
			SetTarget(Target, false);
		}
		LineTarget();
	}

	//no idea what is PAF_SECONDARY
	//probably it is to alter some behaviour in the secondary
	//projectile generation
	//In trapskul.pro it isn't set, yet it has a secondary (invisible) projectile
	//All area effects are created by secondary projectiles

	// the explosions before the first ring and after the last one are only needed to keep the time
	bool rings = Extension->APFlags & APF_RINGS;
	int ring = rings ? CalculateExplosionCount() - 1 - extensionExplosionCount - Extension->SpreadExtra : 0;

	//the secondary projectile will target everyone in the area of effect
	// (several rings are still a single strike)
	if (ring == 0) SecondaryTarget();

	if (Shake) {
		core->timer.SetScreenShake(Point(Shake, Shake), Shake);
		Shake = 0;
	}

	//the center of the explosion could be another projectile played over the target
	//warning: this projectile doesn't inherit any effects, so its payload function
	//won't be doing anything (any effect of PAF_SECONDARY?)

	//remove PAF_SECONDARY if it is buggy, but that will break the 'HOLD' projectile
	if ((Extension->AFlags & PAF_SECONDARY) && Extension->FragProjIdx && (!rings || state == ProjectileState::EXPLODING)) {
		if (Extension->APFlags & APF_TILED) {
			SpawnFragments(Extension);
		} else {
			SpawnFragment(Pos);
		}
	}

	//the center of the explosion is based on hardcoded explosion type (this is fireball.cpp in the original engine)
	//these resources are listed in areapro.2da and served by ProjectileServer.cpp

	//draw it only once, at the time of explosion
	auto nextState = state;

	if (state == ProjectileState::EXPLODING) {
		if (!(ExtFlags & PEF_WALL)) InitExplodingPhase1(); // wall projectiles init it immediately
		nextState = ProjectileState::EXPLODING_AGAIN;
	} else {
		core->GetAudioPlayback().Play(Extension->AreaSound, AudioPreset::Spatial, SFXChannel::Missile, Pos);
	}

	if (rings) {
		children.clear();
		if (!extensionExplosionCount) {
			if (Extension->SpreadCount) InitExplodingPhase1();
		} else if (ring >= 0) {
			SpawnRing(Extension->tileCoord.x + ring * Extension->tileCoord.y);
		}
	} else if (Extension->Spread) {
		SpawnChildren();
	}
	if (Extension->APFlags & APF_WANDER && !duration) {
		duration = core->GetGame()->GameTime + Extension->Delay * (extensionExplosionCount + 1) + Extension->ExplosionRadius / 20;
	}

	if (ExtFlags & PEF_WALL) {
		extensionDelay = 5; // check more often, the limiting is done per-actor
		if (duration < core->GetGame()->GameTime) {
			nextState = ProjectileState::BURNING_DOWN;
		}
	} else if (extensionExplosionCount) {
		extensionDelay = Extension->Delay;
	} else {
		nextState = ProjectileState::BURNING_DOWN;
	}

	return nextState;
}

int Projectile::GetTravelPos(orient_t face) const
{
	if (travelData.anim[face]) {
		return travelData.anim[face].GetCurrentFrameIndex();
	}
	return 0;
}

int Projectile::GetShadowPos(orient_t face) const
{
	if (shadowAnim[face]) {
		return shadowAnim[face].GetCurrentFrameIndex();
	}
	return 0;
}

void Projectile::SetFrames(orient_t face, int frame1, int frame2)
{
	if (travelData.anim[face]) {
		travelData.anim[face].SetFrame(frame1);
	}
	if (shadowAnim[face]) {
		shadowAnim[face].SetFrame(frame2);
	}
}

void Projectile::DrawLine(const Region& vp, orient_t face, BlitFlags flag)
{
	const Game* game = core->GetGame();
	auto iter = path.begin();
	Holder<Sprite2D> frame;
	if (game && game->IsTimestopActive() && !(travelData.flags & TravelData::PTF_TIMELESS)) {
		frame = travelData.anim[face].LastFrame();
		flag |= BlitFlags::GREY;
	} else {
		frame = travelData.anim[face].NextFrame();
	}

	// agannazar's scorcher and the bg1 wand of frost (only known line projectiles)
	// should not have the global tint applied, which is easily tested at night
	while (iter != path.end()) {
		Point pos = iter->point - vp.origin - Point(0, ZPos);
		Draw(frame, pos, flag, tint);
		++iter;
	}
}

// adjust position for arcing paths
void Projectile::BendPosition(Point& pos) const
{
	float_t total_distance = Distance(Origin, Destination);
	float_t travelled_distance = Distance(Origin, Pos);

	// distance travelled along the line, from 0.0 to 1.0
	float_t travelled = travelled_distance / total_distance;
	if (travelled > 1.0) {
		Log(WARNING, "Projectile", "Travelled over full distance ({} = {} / {})! Origin: {}, Destination: {}, Pos: {}", travelled, travelled_distance, total_distance, Origin, Destination, Pos);
		travelled = 1.0;
	}

	// input to sin(): 0 to pi gives us an arc
	float_t arc_angle = travelled * M_PI;

	// calculate the distance between the arc and the current pos
	// (this could use travelled and a larger constant multiplier,
	// to make the arc size fixed rather than relative to the total
	// distance to travel)
	float_t length_of_normal = travelled_distance * std::sin(arc_angle) * 0.3 * ((bend / 2) + 1);
	if (bend % 2) length_of_normal = -length_of_normal;

	// adjust the to-be-rendered point by that distance
	float_t x_vector = (Destination.x - Origin.x) / total_distance;
	float_t y_vector = (Destination.y - Origin.y) / total_distance;
	pos.x += y_vector * length_of_normal;
	pos.y -= x_vector * length_of_normal;
}

// draw pop in/hold/pop out animation sequences
void Projectile::DrawPopping(orient_t face, const Point& pos, BlitFlags flags, const Color& popTint)
{
	const Game* game = core->GetGame();
	Holder<Sprite2D> frame;
	if (game && game->IsTimestopActive() && !(travelData.flags & TravelData::PTF_TIMELESS)) {
		frame = travelData.anim[face].LastFrame();
		flags |= BlitFlags::GREY;
		Draw(frame, pos, flags, popTint);
		return;
	}

	if (ExtFlags & PEF_UNPOP) {
		frame = shadowAnim[0].NextFrame();
		if (shadowAnim[0].endReached) {
			ExtFlags &= ~PEF_UNPOP;
		}
	} else {
		frame = travelData.anim[0].NextFrame();
		if (travelData.anim[0].endReached) {
			travelData.anim[0].playReversed = true;
			travelData.anim[0].SetFrame(0);
			ExtFlags |= PEF_UNPOP;
			frame = shadowAnim[0].NextFrame();
		}
	}
	Draw(frame, pos, flags, popTint);
}

void Projectile::DrawTravel(const Region& viewport, BlitFlags flags)
{
	const Game* game = core->GetGame();

	if (ExtFlags & PEF_HALFTRANS) {
		flags |= BlitFlags::HALFTRANS;
	}

	//static tint (use the tint field)
	if (ExtFlags & PEF_TINT) {
		flags |= BlitFlags::COLOR_MOD;
	}

	//Area tint
	if (travelData.flags & TravelData::PTF_TINT) {
		tint = area->GetLighting(Pos);
		tint.a = 255;
		flags |= BlitFlags::COLOR_MOD;
	}

	orient_t face = GetNextFace(Orientation, NewOrientation);
	if (face != Orientation) {
		SetFrames(face, GetTravelPos(face), GetShadowPos(face));
	}

	Point pos = Pos - viewport.origin;
	if (bend && state == ProjectileState::TRAVELLING && Origin != Destination) {
		BendPosition(pos);
	}

	// set up the tint for the rest of the blits, but don't overwrite the saved one
	Color tint2 = tint;

	if (travelData.flags & TravelData::PTF_TINT && game) {
		game->ApplyGlobalTint(tint2, flags);
	}

	if (light) {
		Draw(light, pos, BlitFlags::DST, tint2);
	}

	if (ExtFlags & PEF_POP) {
		DrawPopping(face, pos, flags, tint2);
		return;
	}

	if (!(ExtFlags & PEF_LINE) && shadowAnim[face]) {
		Holder<Sprite2D> frame = shadowAnim[face].NextFrame();
		Draw(frame, pos, flags | BlitFlags::HALFTRANS, tint2);
	}

	pos.y -= ZPos;

	switch (travelData.flags & TravelData::PTF_TRANS_BLEND) {
		case TravelData::PTF_TRANS:
			flags |= BlitFlags::ONE_MINUS_DST;
			break;
		case TravelData::PTF_BLEND:
			flags |= BlitFlags::DST;
			break;
		case TravelData::PTF_TRANS_BLEND:
			flags |= BlitFlags::SRC;
			break;
	}

	if (ExtFlags & PEF_LINE) {
		DrawLine(viewport, face, flags);
		return;
	}

	if (ExtFlags & PEF_PILLAR) {
		//draw all frames simultaneously on top of each other
		for (int i = 0; i < Aim; i++) {
			if (travelData.anim[i]) {
				Holder<Sprite2D> frame = i ? travelData.anim[i].GetSyncedNextFrame(travelData.anim[0]) : travelData.anim[0].NextFrame();
				Draw(frame, pos, flags, tint2);
				pos.y -= frame->Frame.y;
			}
		}
	} else if (travelData.anim[face]) {
		Holder<Sprite2D> frame;
		if (game && game->IsTimestopActive() && !(travelData.flags & TravelData::PTF_TIMELESS)) {
			frame = travelData.anim[face].LastFrame();
			flags |= BlitFlags::GREY; // move higher if it interferes with other tints badly
		} else {
			frame = travelData.anim[face].NextFrame();
		}
		Draw(frame, pos, flags, tint2);
	}

	if (drawSpark) {
		area->Sparkle(0, SparkColor, SPARKLE_TRAIL, Pos, 0, ZPos);
		drawSpark = 0;
	}
}

int Projectile::GetZPos() const
{
	return ZPos;
}

void Projectile::SetupZPos()
{
	const Actor* act = area->GetActorByGlobalID(Caster);
	if (act) {
		ZPos = int(ProHeights::Normal);
		if (act->ValidTarget(GA_BIGBAD)) {
			ZPos = int(ProHeights::Dragon);
		}
	}

	if (ZPos != int(ProHeights::Dragon) && SFlags & PSF_FLYING) {
		ZPos = int(ProHeights::Normal);
	}

	// insects, some traps and iwd chain lightning stay on the ground
	if (Extension && !(SFlags & PSF_FLYING) && !(ExtFlags & PEF_LINE)) {
		ZPos = 0;
	}
}

void Projectile::SetIdentifiers(const ResRef& resref, size_t idx)
{
	projectileName = resref;
	type = static_cast<ieWord>(idx);
}

bool Projectile::PointInRadius(const Point& p) const
{
	switch (state) {
		//better not trigger on projectiles unset/expired
		case ProjectileState::NEW:
		case ProjectileState::EXPIRED:
			return false;
		case ProjectileState::TRAVELLING:
			return p == Pos;
		default:
			if (p == Pos) return true;
			if (!Extension) return false;
			if (Distance(p, Pos) < Extension->ExplosionRadius) return true;
	}
	return false;
}

//Set gradient color, if type is true then it is static tint, otherwise it is paletted color
void Projectile::SetGradient(int gradient, bool tinted)
{
	//gradients are unsigned chars, so this works
	memset(Gradients, gradient, 7);
	if (tinted) {
		ExtFlags |= PEF_TINT;
	} else {
		travelData.flags |= TravelData::PTF_COLOUR;
	}
}

void Projectile::StaticTint(const Color& newtint)
{
	tint = newtint;
	travelData.flags &= ~TravelData::PTF_TINT; // turn off area tint
}

bool Projectile::IsWaitingForTrigger() const
{
	return state == ProjectileState::AWAITING_TRIGGER;
}

void Projectile::Cleanup()
{
	//neutralise the payload
	effects = EffectQueue();
	//diffuse the projectile
	state = ProjectileState::EXPIRED;
}

void Projectile::Draw(const Holder<Sprite2D>& spr, const Point& p, BlitFlags flags, Color overrideTint) const
{
	Holder<Palette> pal = (spr->Format().Bpp == 1) ? palette : nullptr;
	if (flags & BlitFlags::COLOR_MOD) {
		// FIXME: this may not apply universally
		flags |= BlitFlags::ALPHA_MOD;
	}
	VideoDriver->BlitGameSpriteWithPalette(spr, pal, p, flags | BlitFlags::BLENDED, overrideTint);
}

// all but a few dragons get 0,0 offset
static Point GetCastingOffset(const Actor* actor)
{
	Point offset;
	if (!actor) return offset;
	if (!actor->ValidTarget(GA_BIGBAD)) return offset;

	orient_t direction = actor->GetOrientation();
	orient_t origDirection = direction;
	if (direction > N) {
		direction = FlipOrientation(direction);
	}

	switch (direction) {
		case S:
			offset.x = 0xc;
			offset.y = 0xa3;
			break;
		case SSW:
			offset.x = -0x60;
			offset.y = 0x97;
			break;
		case SW:
			offset.x = -0xb4;
			offset.y = 0x73;
			break;
		case WSW:
			offset.x = -0xe1;
			offset.y = 0x3b;
			break;
		case W:
			offset.x = -0xe9;
			offset.y = 0;
			break;
		case WNW:
			offset.x = -0xd4;
			offset.y = -0x3a;
			break;
		case NW:
			offset.x = -0x9f;
			offset.y = -0x65;
			break;
		case NNW:
			offset.x = -0x5d;
			offset.y = -0x80;
			break;
		case N:
			offset.x = -0xd;
			offset.y = -0x90;
			break;
		default:
			error("Projectile", "Mishandled orientation mirroring: {}!", direction);
	}

	if (origDirection > N) {
		offset.x = -offset.x;
	}

	return offset;
}

// move these two to CharAnimations if they ever become useful elsewhere
// and compute on animation creation (or even cache per circle size)
static int GetEllipseOffset(const Size& ellipse)
{
	int a = ellipse.w * ellipse.w;
	int b = ellipse.h * ellipse.h;
	int c = std::max(1, a + b);
	return 2 * static_cast<int>(std::sqrt(a * b / c));
}

// this is lifted from the EEs, just not centered, not taking existing regions and working on a Size
static Size GetEllipseSize(int circleSize)
{
	Size ellipse;
	ellipse.w = 2 * std::max(1, (circleSize - 1) * 8);
	ellipse.h = static_cast<int>(ellipse.w * 0.6F); // NOTE: not quite 12/16!

	float_t multiplier = EventMgr::TouchInputEnabled ? 1.4F : 1.1F;
	ellipse.w *= multiplier;
	ellipse.h *= multiplier;
	return ellipse;
}

// casting glows are offset by the selection circle distance or hardcoded
Point Projectile::GetStartOffset(const Actor* actor)
{
	// the original also set start to Scriptable->Pos, since this was called on all projectiles
	Point start;
	if (!actor || !actor->GetAnims() || core->HasFeature(GFFlags::PST_STATE_FLAGS)) return start; // unlikely, but does happen

	// check for the hardcoded offset of huge monsters
	Point ptOffset = GetCastingOffset(actor);
	start += ptOffset;
	if (!ptOffset.IsZero()) return start;

	// regular selection circle offset
	Size ellipse = GetEllipseSize(actor->GetAnims()->GetCircleSize());

	int offset;
	switch (actor->GetOrientation()) {
		case S:
		case SSW:
			start.y += ellipse.h / 2;
			break;
		case SW:
		case WSW:
			offset = GetEllipseOffset(ellipse);
			start.x -= offset;
			start.y += offset;
			break;
		case W:
		case WNW:
			start.x -= ellipse.w * 2;
			start.y += 1;
			break;
		case NW:
		case NNW:
			offset = GetEllipseOffset(ellipse);
			start.x -= offset;
			start.y -= offset;
			break;
		case N:
		case NNE:
			start.y -= ellipse.h * 2;
			break;
		case NE:
		case ENE:
			offset = GetEllipseOffset(ellipse);
			start.x += offset;
			start.y -= offset;
			break;
		case E:
		case ESE:
			start.x += ellipse.w * 2;
			start.y += 1;
			break;
		case SE:
		case SSE:
			offset = GetEllipseOffset(ellipse);
			start.x += offset;
			start.y += offset;
			break;
		default: // currently impossible
			error("Projectile", "Bad orientation!");
	}
	return start;
}

}
