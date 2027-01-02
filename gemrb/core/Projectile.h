// SPDX-FileCopyrightText: 2006 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

/**
 * @file Projectile.h
 * Declares Projectile, class for supporting functionality of spell/item projectiles
 * @author The GemRB Project
 */


#ifndef PROJECTILE_H
#define PROJECTILE_H

#include "exports.h"
#include "ie_types.h"

#include "Animation.h"
#include "EffectQueue.h"
#include "Orientation.h"
#include "Palette.h"
#include "PathFinder.h"
#include "Polygon.h"

#include "Audio/Playback.h"

#include <list>
#include <map>

namespace GemRB {

class AnimationFactory;

// various special heights/Zs hardcoded in the originals
enum class ProHeights {
	None = 0, // pst casting glows
	Normal = 0x23, // also when Spark Flag Fly = 1
	Dragon = 0x90,
	Background = 50 // this is supposed to move the projectile to the background
};

enum class ProjectileState {
	NEW,
	TRAVELLING, // moving towards target
	AWAITING_TRIGGER, // hovering over target, waiting to trigger
	HIT, // hit target
	EXPLODING, // first explosion
	EXPLODING_AGAIN, // any subsequent explosion
	BURNING_DOWN, // children still there
	EXPIRED
};

//projectile spark flags
#define PSF_SPARKS        1
#define PSF_FLYING        2
#define PSF_LOOPING       4 //looping sound
#define PSF_LOOPING2      8 //looping second sound
#define PSF_IGNORE_CENTER 16
#define PSF_BACKGROUND    32
//gemrb specific internal flag
#define PSF_SOUND2 0x80000000 //already started sound2

//projectile extended travel flags (gemrb specific)
#define PEF_BOUNCE   1 //bounce from walls (lightning bolt)
#define PEF_CONTINUE 2 //continue as a travel projectile after trigger (lightning bolt)
//TODO: This can probably be replaced by an area projectile trigger (like skull trap, glyph)
#define PEF_FREEZE     4 //stay around (ice dagger)
#define PEF_NO_TRAVEL  8 //all instant projectiles (draw upon holy might, finger of death)
#define PEF_TRAIL      16 //trail bams facing value uses the same field as the travel projectile (otherwise it defaults to 9) (shout in iwd)
#define PEF_CURVE      32 //curved path (magic missile)
#define PEF_RANDOM     64 //random starting frame for animation (?)
#define PEF_PILLAR     128 //draw all cycles simultaneously on top of each other (call lightning, flamestrike)
#define PEF_HALFTRANS  256 //half-transparency (holy might)
#define PEF_TINT       512 //use palette gradient as tint
#define PEF_ITERATION  1024 //create another projectile of type-1 (magic missiles)
#define PEF_DEFSPELL   2048 //always apply the default spell on the caster
#define PEF_FALLING    4096 //projectile falls down vertically (cow)
#define PEF_INCOMING   8192 //projectile falls in on trajectory (comet)
#define PEF_LINE       16384 //solid line between source and target (agannazar's scorcher)
#define PEF_WALL       32768 //solid line in front of source, crossing target (wall of fire)
#define PEF_BACKGROUND 0x10000 //draw under target,overrides flying (dimension door)
#define PEF_POP        0x20000 //draw travel bam, then shadow, then travel bam backwards
#define PEF_UNPOP      0x40000 //draw shadow, then travel bam (this is an internal flag)
//TODO: The next flag is probably not needed, it is done by a separate area hit animation
#define PEF_FADE      0x80000 //gradually fade on spot if used with PEF_FREEZE (ice dagger)
#define PEF_TEXT      0x100000 //display text during setup
#define PEF_WANDERING 0x200000 //random movement (no real path)
#define PEF_CYCLE     0x400000 //random cycle
#define PEF_RGB       0x800000 //rgb pulse on hit
// 0x1000000 is unused
#define PEF_NOTIDS    0x2000000 //negate IDS check
#define PEF_NOTIDS2   0x4000000 //negate secondary IDS check
#define PEF_BOTH      0x8000000 //both IDS check must succeed
#define PEF_DELAY     0x10000000 //delay payload until travel projectile cycle ends
#define PEF_LIMITPATH 0x20000000 //PEF_CONTINUE projectiles end at the target (lance of disruption)
#define PEF_STILL     0x40000000 //everybody stands still from its launch until a second after the last explosion (blade storm)

//projectile area flags
#define PAF_VISIBLE    1 //the travel projectile is visible until explosion; CPROJECTILEAREAFILEFORMAT_FLAGS_CENTERBAM
#define PAF_INANIMATE  2 //target inanimates
#define PAF_TRIGGER    4 //explosion needs to be triggered
#define PAF_DELAYED    8 // one explosion at a time, a delayed trigger
#define PAF_SECONDARY  16 //secondary projectiles at explosion
#define PAF_FRAGMENT   32 //fragments (charanimation) at explosion
#define PAF_ENEMY      64 //target party or not party
#define PAF_PARTY      128 //target party
#define PAF_TARGET     (64 | 128)
#define PAF_LEV_MAGE   256
#define PAF_LEV_CLERIC 512
#define PAF_VVC        1024 // played at center
#define PAF_CONE       2048 //enable cone shape
#define PAF_NO_WALL    0x1000 //pass through walls; CPROJECTILEAREAFILEFORMAT_FLAGS_IGNORELOS
#define PAF_TRIGGER_D  0x2000 //delayed trigger (only if animation is over 30) and first explosion (example: dragon's breath); CPROJECTILEAREAFILEFORMAT_FLAGS_CENTERBAMWAIT
#define PAF_DELAY      0x4000 // CPROJECTILEAREAFILEFORMAT_FLAGS_FORCEINITIALDELAY
#define PAF_AFFECT_ONE 0x8000 // CPROJECTILEAREAFILEFORMAT_FLAGS_ONETARGETONLY

//area projectile flags (in areapro.2da)
//this functionality was hardcoded in the original engine, so the bit flags are
//completely arbitrary (i assign them as need arises)
//child projectiles need to be tinted (example: stinking cloud, counter example: fireball)
#define APF_TINT 1
//child projectiles fill the whole area (example: stinking cloud, counter example: fireball)
#define APF_FILL 2
//child projectiles start in their destination (example: icestorm, counter example: fireball)
#define APF_SCATTER 4
//the explosion vvc has gradient (example: icestorm, counter example: fireball)
#define APF_VVCPAL 8
//there is an additional added scatter after the initial spreading ring
#define APF_SPREAD 16
//the spread projectile needs gradient colouring,not tint (example:web, counter example: stinking cloud)
#define APF_PALETTE 32
//use both animations: the secondary one is a ring that runs to the edge, the spread fills the area
#define APF_BOTH 64
//more child projectiles
#define APF_MORE 128
//apply spell on caster if failed to find target
#define APF_SPELLFAIL 256
//multiple directions
#define APF_MULTIDIR 512
//target HD counting
#define APF_COUNT_HD 1024
//target flag enemy ally switched
#define APF_INVERT_TARGET 2048
//tiled AoE animation (in cones: rows of 1, 2, 3 ... copies)
#define APF_TILED    4096
#define APF_PLAYONCE 8192
//child projectiles are solid, they don't glow (example: grease, counter example: cloudkill)
#define APF_OPAQUE 16384
// half of the filler pieces lie at the edge, the others are spread evenly instead of crowding in the middle
#define APF_EDGE 32768
// the filler pieces differ, each uses a random cycle (example: entangle, counter example: bg2 web)
#define APF_CYCLE 65536
// the filler pieces fall from the sky, see UpdateFall (example: meteor swarm)
#define APF_FALL 131072
// the ring (or cone) starts with a few pieces, the others appear on the way to the edge (examples: fireball, cone of cold)
#define APF_STAGGER 262144
// at the end the filler pieces vanish one after the other, from the edge to the center (example: web)
#define APF_RETREAT 524288
// the explosion spreads slower than the projectile flies (example: bg1 fireball)
#define APF_SLOW 1048576
// just a few filler pieces, each starts again at another place when its animation is over (example: iwd ice storm)
#define APF_WANDER 2097152
// each explosion is a ring of SpreadCount pieces that stay where they are (example: pst blade storm)
// tileCoord.x is the radius of the first ring, tileCoord.y the distance to the next one
// the first SpreadExtra explosions and the last one have no ring, the center animation is played with the first and the last one
// without pieces it's only a delayed strike (example: pst blacksphere, SpreadOpacity belongs to the center animation then)
#define APF_RINGS 4194304

struct ConeShape {
	int minDeg = 0;
	int maxDeg = 0;
	int degOffset = 0;
	void SetupCone(ieWord width, orient_t orientation); // deliberately not providing as a ctor
};

// special (not using char animations)
// using std::vector over std::array for better movability
// the array will always be MAX_ORIENT in size
using AnimArray = std::vector<Animation>;

// travel projectile details
struct TravelData {
	ieDword flags = 0;
	AnimArray anim;
	ResRef VVC;
	std::array<ResRef, 3> trailBAM {};
	std::array<ieWord, 3> trailSpeed {};
	Holder<PlaybackHandle> sound;

	// projectile travel flags
	enum : int {
		PTF_COLOUR = 1, // fake colours
		PTF_SMOKE = 2, // has smoke
		// bg2: 4 smoke is false colored
		PTF_TINT = 8, // tint projectile
		// bg2: 16 height
		PTF_SHADOW = 32, // has shadow bam
		PTF_LIGHT = 64, // has light shadow / glow
		PTF_TRANS = 128, // glBlendFunc(GL_ONE_MINUS_DST_COLOR, GL_ONE);
		PTF_BRIGHTEN = 256, // brighten alpha; CPROJECTILEBAMFILEFORMAT_FLAGS_BRIGHTEST in bg2
		PTF_BLEND = 512, // glBlendFunc(GL_DST_COLOR, GL_ONE);
		PTF_TRANS_BLEND = (PTF_TRANS | PTF_BLEND), // glBlendFunc(GL_SRC_COLOR, GL_ONE); IWD only?
		// 0x100 and 0x200: FLAGS_BRIGHTESTIFFAST, BRIGHTEST3DONLYOFF
		PTF_TIMELESS = 0x4000, // GemRB extension to differentiate projectiles that ignore timestop
	};
};

struct ProjectileExtension {
	ieDword AFlags;
	ieWord TriggerRadius;
	ieWord ExplosionRadius;
	ResRef SoundRes; //used for areapro.2da explosion sound
	ieWord Delay;
	ieWord FragAnimID;
	ieWord FragProjIdx;
	ieByte ExplosionCount;
	ieByte ExplType;
	ieWord ExplColor; // a byte in the original, followed by padding
	ieWord ExplProjIdx;
	ResRef VVCRes; //used for areapro.2da second resref (center animation)
	ieWord ConeWidth;
	//these are GemRB specific (from areapro.2da)
	ieDword APFlags; //areapro.2da flags
	ResRef Spread; //areapro.2da first resref
	ResRef Secondary; //areapro.2da third resref
	ResRef AreaSound; //areapro.2da second sound resource
	//used for target or HD counting
	ieWord DiceCount;
	ieWord DiceSize;
	Point tileCoord;
	ieByte SpreadOpacity; // 0: blended
	ieByte SpreadCount; // how many pieces wander about at once (APF_WANDER), 0: 6 to 16
	ieByte SpreadExtra; // and up to this many more by chance (see also APF_RINGS)
	Gem_Polygon wall;
};

class GEM_EXPORT Projectile {
public:
	Projectile() noexcept;
#if _MSC_VER
	// GCC doesnt like it if these are defaulted
	// MSVC doesnt like it if they are not
	~Projectile() noexcept = default;

	Projectile(const Projectile&) noexcept = default;
	Projectile(Projectile&&) noexcept = default;

	Projectile& operator=(const Projectile&) noexcept = default;
	Projectile& operator=(Projectile&&) noexcept = default;
#endif

	ieWord Speed = 20; // (horizontal) pixels / tick
	ieDword SFlags = PSF_FLYING;
	ResRef FiringSound;
	ResRef ArrivalSound;
	ieDword SparkColor = 0;
	ieDword ExtFlags = 0;
	ieStrRef StrRef = ieStrRef::INVALID;
	Color RGB;
	ieWord ColorSpeed = 0;
	ieWord Shake = 0;
	ieWord IDSType = 0;
	ieWord IDSValue = 0;
	ieWord IDSType2 = 0;
	ieWord IDSValue2 = 0;
	ResRef failureSpell;
	ResRef successSpell;
	ieWord StayTime = 0; // for how many ticks an animation with a beginning, a repeating middle and an end is there
	ieWord THAC0 = 0; // if set, everybody has to be hit by an attack roll first
	////// gap
	TravelData travelData;
	ResRef BAMRes1;
	ResRef BAMRes2;
	ieByte Seq1 = 0;
	ieByte Seq2 = 0;
	ieWord LightX = 0;
	ieWord LightY = 0;
	ieWord LightZ = 0;
	ResRef PaletteRes;
	ieByte Gradients[7] {};
	ieByte SmokeSpeed = 0;
	ieByte SmokeGrad[7] {};
	ieByte Aim = 0; // original bg2: m_numDirections, a list of {1, 5, 9}
	ieWord SmokeAnimID = 0;
	unsigned int Range = 0;
	//these are public but not in the .pro file
	Holder<ProjectileExtension> Extension;
	Holder<Palette> palette = nullptr;
	int form = 0; // gemrb extension

private:
	ResRef smokebam;
	tick_t timeStartStep = 0;
	//attributes from moveable object
	orient_t Orientation = S;
	orient_t NewOrientation = S;
	Path path; // whole path
	size_t firstHit = 0; // PEF_CONTINUE projectiles hit nobody before this step of the path
	//similar to normal actors
	Map* area = nullptr;
	Point Pos = Point(-1, -1);
	int ZPos = 0;
	Point Destination = Pos;
	Point Origin;
	ieDword Caster = 0; // the globalID of the caster actor
	int Level = 0; // the caster's level
	ieDword Target = 0; // the globalID of target actor
	ieDword FakeTarget = 0; // a globalID for target that isn't followed
	std::map<ieDword, uint32_t> lineTargets; // a list of PEF_LINE targets
	ProjectileState state = ProjectileState::NEW;
	//saved in area
	ResRef projectileName; // used also for namesake externalized spells
	ieWord type = 0;
	//these come from the extension area
	int extensionDelay = 0;
	// pieces of explosions wait this long before they appear
	int onset = 0;
	int extensionExplosionCount = 0;
	int extensionTargetCount = 0;
	Color tint;

	AnimArray shadowAnim;

	Holder<Sprite2D> light = nullptr; // this is just a round/halftrans sprite, has no animation
	EffectQueue effects;
	std::list<Projectile> children;
	std::vector<Point> childLocations; // for persistence across child generations
	int pathcounter = 0x7fff;
	int bend = 0;
	int drawSpark = 0;

	// time-based duration for walls, instead of tracking ExplosionCount
	uint32_t duration = 0;

public:
	void SetCaster(ieDword t, int level);
	ieDword GetCaster() const;
	bool FailedIDS(const Actor* target) const;
	bool Missed(const Actor* target) const;
	bool IsWaitingForTrigger() const;
	void SetState(ProjectileState newState) { state = newState; };
	void SetTarget(ieDword t, bool fake);
	void SetTarget(const Point& p);
	bool PointInRadius(const Point& p) const;
	void Cleanup();

	Point GetPos() const { return Pos; }
	int GetZPos() const;
	void SetupZPos();
	inline Point GetDestination() const { return Destination; }
	inline const ResRef& GetName() const { return projectileName; }
	inline ieWord GetType() const { return type; }
	//This assumes that the effect queue cannot be bigger than 65535
	//which is a sane expectation
	EffectQueue& GetEffects()
	{
		return effects;
	}

	const EffectQueue& GetEffects() const
	{
		return effects;
	}

	inline orient_t GetOrientation() const
	{
		return Orientation;
	}
	//no idea if projectiles got height, using y
	inline int GetHeight() const
	{
		//if projectile is drawn absolutely on the ground
		if (SFlags & PSF_BACKGROUND) {
			return 0;
		}
		//if projectile is drawn behind target (not behind everyone)
		if (ExtFlags & PEF_BACKGROUND) {
			return Pos.y - int(ProHeights::Background);
		}

		return Pos.y + ZPos;
	}

	void SetIdentifiers(const ResRef& name, size_t idx);

	void SetEffectsCopy(const EffectQueue& eq, const Point& source);

	//don't forget to set effects to NULL when the projectile discharges
	//unexploded projectiles are responsible to destruct their payload

	inline void SetEffects(EffectQueue&& fx)
	{
		effects = std::move(fx);
	}

	inline void SetOrientation(orient_t value, bool slow)
	{
		//MAX_ORIENT == 16, so we can do this
		NewOrientation = value;
		if (!slow) {
			Orientation = NewOrientation;
		}
	}

	void Setup();
	//sets how long a created travel projectile will hover over a spot
	//before vanishing (without the need of area extension)
	void SetDelay(int delay);
	void MoveTo(Map* map, const Point& Des);
	//handle phases, return 0 when expired
	void Update();
	void UpdateChildren();
	void Withdraw();
	void UpdateStay();
	Region DrawingRegion(const Region& viewPort) const;
	//draw object
	void Draw(const Region& screen, BlitFlags flags);
	void SetGradient(int gradient, bool tinted);
	void StaticTint(const Color& newtint);
	bool IsStillIntact() const;
	static Point GetStartOffset(const Actor* actor);

private:
	//creates a child projectile with current_projectile_id - 1
	void CreateIteration();
	AnimArray CreateAnimations(const ResRef& bam, ieByte seq);
	//pillar type animations
	AnimArray CreateCompositeAnimation(const AnimationFactory& af, ieByte seq) const;
	//oriented animations (also simple ones)
	AnimArray CreateOrientedAnimations(const AnimationFactory& af, ieByte seq) const;
	void GetPaletteCopy(const AnimArray&, Holder<Palette>& pal) const;
	void GetSmokeAnim();
	//apply spells and effects on the target, only in single travel mode
	//area effect projectiles call a separate single travel projectile for each affected target
	void Payload();
	//if there is an extension, convert to exploding or wait for trigger
	ProjectileState EndTravel();
	void ProcessEffects(EffectQueue& projQueue, Scriptable* owner, Actor* target, bool apply) const;
	//apply default spell
	void ApplyDefault() const;
	//stops the current sound
	void StopSound();
	//kickstarts the secondary sound
	void UpdateSound();
	//reached end of single travel missile, explode or expire now
	ProjectileState GetNextTravelState();
	ProjectileState GetNextExplosionState();
	//drop a BAM or VVC on the trail path, return the length of the animation
	int AddTrail(const ResRef& BAM, const ieByte* pal, const Point& place, bool smoke = false) const;
	void AddSmoke(const Point& next) const;
	ProjectileState DoStep();
	void LineTarget(); // line projectiles (walls, scorchers)
	void LineTarget(Path::const_iterator beg, Path::const_iterator end);
	void SecondaryTarget(); //area projectiles (circles, cones)
	bool InCone(const Actor* actor, const ConeShape& cone) const;
	void SetupWall() const;
	ProjectileState CheckTrigger(unsigned int radius);
	void BendPosition(Point& pos) const;
	void DrawPopping(orient_t face, const Point& pos, BlitFlags flags, const Color& popTint);
	void DrawLine(const Region& screen, orient_t face, BlitFlags flag);
	void DrawTravel(const Region& screen, BlitFlags flags);
	void DrawChildren(const Region& screen, BlitFlags flags);
	void InitExplodingPhase1() const;
	void SpawnConeTiles();
	void SpawnRing(int radius);
	void SpawnChildren();
	void SpawnChild(const ResRef& bam, size_t idx, size_t count, int apFlags, bool firstExplosion);
	void SetupChild(Projectile& child) const;
	void UpdateFall(int age);
	void SpawnFragment(Point& pos) const;
	void SpawnFragments(const Holder<ProjectileExtension>& extension) const;
	void DrawExploded(const Region& screen, BlitFlags flags);
	int GetTravelPos(orient_t face) const;
	int GetShadowPos(orient_t face) const;
	void SetFrames(orient_t face, int frame1, int frame2);

	//logic to resolve target when single projectile hit destination
	int CalculateTargetFlag() const;
	//logic to resolve the explosion count (may be based on caster level)
	int CalculateExplosionCount() const;

	Actor* GetTarget();
	void NextTarget(const Point& p);
	bool HasBeenHitRecently(ieDword targetID, uint32_t time) const;
	void SetupPalette(const AnimArray&, Holder<Palette>& pal, const ieByte* gradients) const;

	void Draw(const Holder<Sprite2D>& spr, const Point& p,
		  BlitFlags flags, Color overrideTint) const;
};

static_assert(std::is_nothrow_move_constructible<Projectile>::value, "Projectile should be noexcept MoveConstructible");

}

#endif // PROJECTILE_H
