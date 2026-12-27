// SPDX-FileCopyrightText: 2006 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Particles.h"

#include "CharAnimations.h"
#include "Game.h"
#include "Interface.h"
#include "TableMgr.h"

#include "Video/Video.h"

namespace GemRB {

Color sparkcolors[MAX_SPARK_COLOR][MAX_SPARK_PHASE] {};
bool inited = false;

static const int spark_color_indices[MAX_SPARK_COLOR] = { 12, 5, 0, 6, 1, 8, 2, 7, 9, 3, 4, 10, 11 };

static void TranslateColor(const char* value, Color& color)
{
	//if not RGB then try to interpret it as a dword
	if (strnicmp(value, "RGB(", 4) != 0) {
		uint32_t c = strtounsigned<uint32_t>(value);
		color = Color::FromABGR(c);
	} else {
		sscanf(value + 4, "%hhu,%hhu,%hhu)", &color.r, &color.g, &color.b);
	}
}

static void InitSparks()
{
	AutoTable tab = gamedata->LoadTable("sprklclr");
	if (!tab)
		return;

	for (auto& phase : sparkcolors) {
		for (auto& color : phase) {
			color.a = 0xff;
		}
	}
	TableMgr::index_t i = tab->GetRowCount();
	if (i > MAX_SPARK_COLOR) {
		i = MAX_SPARK_COLOR;
	}
	while (i--) {
		for (int j = 0; j < MAX_SPARK_PHASE; j++) {
			TableMgr::index_t idx = spark_color_indices[i];
			const char* value = tab->QueryField(idx, j).c_str();
			TranslateColor(value, sparkcolors[i][j]);
		}
	}
	inited = true;
}

Particles::Particles(int s)
{
	points.resize(s);
	/*
	for (int i=0;i<MAX_SPARK_PHASE;i++) {
		bitmap[i]=NULL;
	}
	*/
	if (!inited) {
		InitSparks();
	}
	size = last_insert = s;
}

void Particles::SetColorIndex(ieByte c)
{
	colorIdx = c;
	color = Color();
}

void Particles::SetBitmap(unsigned int FragAnimID)
{
	fragments = std::make_unique<CharAnimations>(FragAnimID, 0);
}

bool Particles::AddNew(const Point& point)
{
	int st;

	switch (path) {
		case SP_PATH_EXPL:
			st = pos.h + last_insert % 15;
			break;
		case SP_PATH_RAIN:
		case SP_PATH_FLIT:
			st = core->Roll(3, 5, MAX_SPARK_PHASE) << 4;
			break;
		case SP_PATH_FOUNT:
			st = (MAX_SPARK_PHASE + 2 * pos.h);
			break;
		case SP_PATH_FALL:
		default:
			st = (MAX_SPARK_PHASE + pos.h) << 4;
			break;
	}
	int i = last_insert;
	while (i--) {
		if (points[i].state == -1) {
			points[i].state = st;
			points[i].pos = point;
			last_insert = i;
			return false;
		}
	}
	i = size;
	while (i-- != last_insert) {
		if (points[i].state == -1) {
			points[i].state = st;
			points[i].pos = point;
			last_insert = i;
			return false;
		}
	}
	return true;
}

// how long fragments lie around (ticks) and how long they take to vanish afterwards
static constexpr int FragmentRest = 75;
static constexpr int FragmentFade = 30;

// all of them start at the center
void Particles::Throw()
{
	for (auto& piece : points) {
		piece.state = FragmentRest + FragmentFade;
		piece.pos = Point(pos.w / 2, pos.h);
		piece.speed = Point(RAND(-5, 5), RAND(-5, 5));
		piece.height = pos.h;
		piece.rise = RAND(2, 13);
		piece.shape = RAND(0, MAX_ORIENT - 1);
		piece.frame = RAND(0, 15);
	}
}

bool Particles::UpdateFragments()
{
	bool drawn = false;
	for (auto& piece : points) {
		if (piece.state == -1) continue;
		drawn = true;

		// it already lies on the ground
		if (!piece.height && !piece.rise) {
			piece.state--;
			continue;
		}

		piece.pos += piece.speed;
		piece.height += piece.rise;
		piece.rise--;
		piece.frame++;
		if (piece.height <= 0) {
			piece.height = 0;
			piece.rise = -piece.rise * RAND(1, 3) / 4;
			if (piece.rise == 1) piece.rise = 0;
		}
	}
	return drawn;
}

void Particles::DrawFragment(const Element& piece, const Point& p) const
{
	//IE_ANI_CAST stance has a simple looping animation
	const auto* anims = fragments->GetAnimation(IE_ANI_CAST, ClampToOrientation(piece.shape));
	if (!anims || anims->empty()) return;

	const auto& anim = anims->at(0);
	Holder<Sprite2D> frame = anim->GetFrame(piece.frame % anim->GetFrameCount());
	if (!frame) return;

	Color tint(255, 255, 255, 255);
	BlitFlags flags = BlitFlags::BLENDED;
	if (piece.state < FragmentFade) {
		tint.a = uint8_t(255 * piece.state / FragmentFade);
		flags |= BlitFlags::ALPHA_MOD;
	}

	Holder<Palette> palette = fragments->GetPartPalette(0);
	Point ground = piece.pos - p;
	if (fragments->GetFlags() & AV_GLOW) {
		// eg. the runes of the iwds, which don't add their light
		palette = MakeHolder<Palette>(*(palette ? palette : frame->GetPalette()));
		palette->SetBrightnessAsOpacity();
	} else {
		Color black(0, 0, 0, tint.a);
		VideoDriver->BlitGameSprite(frame, ground, flags | BlitFlags::COLOR_MOD | BlitFlags::HALFTRANS, black);
	}

	const Game* game = core->GetGame();
	if (game) game->ApplyGlobalTint(tint, flags);
	VideoDriver->BlitGameSpriteWithPalette(frame, palette, ground - Point(0, piece.height), flags, tint);
}

// the originals show one shower of these for every step of a projectile
void Particles::Drop()
{
	for (auto& spark : points) {
		spark.life = RAND(18, 40);
		spark.state = spark.life;
		spark.pos = Point(RAND(0, pos.w - 1), RAND(0, 10));
	}
	phase = P_FADE;
}

void Particles::DrawDrop(const Element& spark, const Point& p) const
{
	float_t age = 1 - float_t(spark.state) / spark.life;
	int fallen = int((pos.h - 2) * age * age);
	int colorPhase = Clamp(int(age * 10) - 3, 0, MAX_SPARK_PHASE - 1);

	Color clr = sparkcolors[colorIdx][colorPhase];
	clr.r = uint8_t(std::min(255, clr.r * spark.brightness));
	clr.g = uint8_t(std::min(255, clr.g * spark.brightness));
	clr.b = uint8_t(std::min(255, clr.b * spark.brightness));
	VideoDriver->DrawPoint(spark.pos - p + Point(0, fallen), clr);
}

void Particles::Draw(Point p)
{
	const Game* game = core->GetGame();

	if (owner) {
		p -= pos.origin;
	}

	if (path == SP_PATH_THROW) {
		for (const auto& piece : points) {
			if (piece.state != -1) DrawFragment(piece, p);
		}
		return;
	}

	if (path == SP_PATH_DROP) {
		for (const auto& spark : points) {
			if (spark.state != -1) DrawDrop(spark, p);
		}
		return;
	}

	ieWord i = size;
	while (i--) {
		if (points[i].state == -1) {
			continue;
		}
		int state;

		switch (path) {
			case SP_PATH_FLIT:
			case SP_PATH_RAIN:
				state = points[i].state >> 4;
				break;
			default:
				state = points[i].state;
				break;
		}

		int length; //used only for raindrops
		if (state >= MAX_SPARK_PHASE) {
			constexpr int maxDropLength = 10;
			length = maxDropLength - std::abs(state - MAX_SPARK_PHASE - maxDropLength);
			state = 0;
		} else {
			state = MAX_SPARK_PHASE - state - 1;
			length = 0;
		}
		Color clr = color;
		if (!clr.Packed()) {
			clr = sparkcolors[colorIdx][state];
		}
		switch (type) {
			case SP_TYPE_BITMAP:
				/*
			if (bitmap[state]) {
				Holder<Sprite2D> frame = bitmap[state]->GetFrame(points[i].state&255);
				video->BlitGameSprite(frame,
					points[i].pos.x+screen.x,
					points[i].pos.y+screen.y, 0, clr,
					NULL, NULL, &screen);
			}
			*/
				if (fragments) {
					//IE_ANI_CAST stance has a simple looping animation
					const auto* anims = fragments->GetAnimation(IE_ANI_CAST, ClampToOrientation(i));
					if (!anims) {
						break;
					}

					const auto anim = anims->at(0);
					Holder<Sprite2D> nextFrame = anim->GetFrame(anim->GetCurrentFrameIndex());

					BlitFlags flags = BlitFlags::NONE;
					if (game) game->ApplyGlobalTint(clr, flags);

					VideoDriver->BlitGameSpriteWithPalette(nextFrame, fragments->GetPartPalette(0),
									       points[i].pos - p, flags, clr);
				}
				break;
			case SP_TYPE_CIRCLE:
				VideoDriver->DrawCircle(points[i].pos - p, 2, clr);
				break;
			// this is more like a raindrop
			case SP_TYPE_LINE:
				if (length) {
					int y = length > 3 ? i & 1 : 0;
					VideoDriver->DrawLine(points[i].pos - p, points[i].pos - p + Point(y, length), clr);
				}
				break;
			case SP_TYPE_POINT:
			default:
				VideoDriver->DrawPoint(points[i].pos - p, clr);
				break;
		}
	}
}

void Particles::AddParticles(int count)
{
	while (count--) {
		Point p;

		switch (path) {
			case SP_PATH_EXPL:
				p.x = pos.w / 2 + RAND(1, pos.w / 2) + pos.w / 4;
				p.y = pos.h / 2 + (last_insert & 7);
				break;
			case SP_PATH_RAIN:
			case SP_PATH_FLIT:
				p.x = RAND(1, pos.w);
				p.y = RAND(1, pos.h);
				break;
			case SP_PATH_FOUNT:
				p.x = RAND(1, pos.w / 2) + pos.w / 4;
				p.y = RAND(1, pos.h / 2);
				break;
			case SP_PATH_FALL:
			default:
				p.x = RAND(1, pos.w);
				p.y = RAND(1, pos.h / 2);
				break;
		}
		if (AddNew(p)) {
			break;
		}
	}
}

int Particles::Update()
{
	int drawn = false;

	if (phase == P_EMPTY) {
		return drawn;
	}

	// emulate 30 FPS
	tick_t time = GetMilliseconds();
	if (time - lastUpdate < 1000 / 30) return drawn;
	lastUpdate = time;

	if (path == SP_PATH_THROW) {
		drawn = UpdateFragments();
		if (!drawn) phase = P_EMPTY;
		return drawn;
	}

	if (timetolive) {
		if (timetolive < core->GetGame()->GameTime) {
			spawn_type = SP_SPAWN_NONE;
			phase = P_FADE;
		}
	}

	int grow;
	switch (spawn_type) {
		case SP_SPAWN_NONE:
			grow = 0;
			break;
		case SP_SPAWN_FULL:
			grow = size;
			spawn_type = SP_SPAWN_NONE;
			break;
		case SP_SPAWN_SOME:
		default:
			grow = size / 10;
	}
	for (int i = 0; i < size; i++) {
		if (points[i].state == -1) {
			continue;
		}
		drawn = true;
		if (!points[i].state) {
			grow++;
		}
		points[i].state--;

		switch (path) {
			case SP_PATH_FALL:
				points[i].pos.y += 3 + ((i >> 2) & 3);
				points[i].pos.y %= pos.h;
				break;
			case SP_PATH_RAIN:
				points[i].pos.x += pos.w + (i & 1);
				points[i].pos.x %= pos.w;
				points[i].pos.y += 3 + ((i >> 2) & 3);
				points[i].pos.y %= pos.h;
				break;
			case SP_PATH_FLIT:
				if (points[i].state <= MAX_SPARK_PHASE << 4) {
					break;
				}
				points[i].pos.x += RAND(1, 3) + pos.w - 2;
				points[i].pos.x %= pos.w;
				points[i].pos.y += (i & 3) + 1;
				break;
			case SP_PATH_EXPL:
				points[i].pos.y += 1;
				break;
			case SP_PATH_DROP:
				// they only start to twinkle after a moment
				if (points[i].life - points[i].state > 5) points[i].brightness = RAND(1, 4);
				break;
			case SP_PATH_FOUNT:
				if (points[i].state <= MAX_SPARK_PHASE) {
					break;
				}
				if (points[i].state < (MAX_SPARK_PHASE + pos.h)) {
					if ((points[i].state & 7) == 7) {
						points[i].pos.x += (i & 3) - 1;
					}
					points[i].pos.y += 2;
				} else {
					if ((points[i].state & 7) == 7) {
						points[i].pos.x += (i & 3) - 1;
					}
					points[i].pos.y -= 2;
				}
				break;
		}
	}
	if (phase == P_GROW) {
		AddParticles(grow);
		drawn = true;
	}
	if (!drawn) {
		phase = P_EMPTY;
	}
	return drawn;
}

}
