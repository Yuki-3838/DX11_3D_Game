#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "EffectBatch.h"

/**
 * @class EnemyMotionEffects
 * @brief 敵の体の動きに付ける演出。土煙・地面を走る衝撃の輪・咆哮の衝撃波をまとめて扱う。
 *
 * @details
 * どれも「重いものが動いた」ことを見せるためのもの。いつ・どこに出すかはシーン側が
 * 敵の骨の位置と状態から決め、このクラスは出す・進める・描くだけを受け持つ。
 *
 * 見た目は EffectBatch の煙・輪の画像(Kenney Particle Pack)を回しながら重ねて作る。
 * 以前は中心が濃い円盤を並べていたため、土煙がきれいな丸の集まりに見えていた。
 * 煙の画像はちぎれた輪郭と中のムラを持つので、回して重ねるだけで土煙らしくなる。
 * 炎と違って土煙は自分で光らないので、加算ではなく**半透明**で描く(加算にすると土煙が光って見える)。
 *
 * 深度は2通りに分ける。
 * - 土煙・地面の輪 … 比べるが書き込まない。敵の体の向こう側の土煙は体に隠れる。
 * - 咆哮の衝撃波   … 比べない。口元から広がる大きな輪なので、比べると体や床で途中が欠ける。
 *
 * 使い方:
 *   Initialize()                       … シーンの初期化時に1度
 *   SpawnDust(...) / SpawnGroundRing(...) / SpawnRoarRing(...) … 出したい瞬間に
 *   Update(dt)                         … 毎フレーム
 *   Draw(viewMatrix)                   … 描画時(キャラクターの後)
 */
class EnemyMotionEffects
{
public:
	void Initialize()
	{
		m_batch.Initialize(MAX_QUADS);
		m_initialized = true;
	}

	void Clear()
	{
		m_puffs.clear();
		m_groundRings.clear();
		m_roarRings.clear();
		m_drips.clear();
	}

	bool IsEmpty() const
	{
		return m_puffs.empty() && m_groundRings.empty() && m_roarRings.empty() && m_drips.empty();
	}

	// 撮影のログ用。いま出ているよだれの数。
	std::size_t GetDripCount() const { return m_drips.size(); }

	// 撮影のログ用。いま出ている土煙の粒・地面の輪・咆哮の輪の数。
	std::size_t GetPuffCount() const { return m_puffs.size(); }
	std::size_t GetRingCount() const { return m_groundRings.size() + m_roarRings.size(); }

	/**
	 * @brief 土煙を舞い上げる。
	 * @param position 出す場所(地面の高さ)。
	 * @param push     土煙全体を流す速さと向き(足を蹴り出した向き・滑っている向きなど)。
	 * @param count    粒の数。
	 * @param spread   横へ散る速さ。強く踏むほど大きくする。
	 * @param size     粒の大きさ(広がり切ったときの半径)。
	 * @param lifetime 消えるまでの時間。
	 * @param alpha    濃さ。
	 */
	void SpawnDust(
		const Vector3& position,
		const Vector3& push,
		int count,
		float spread,
		float size,
		float lifetime,
		float alpha)
	{
		for (int i = 0; i < count; ++i)
		{
			if (m_puffs.size() >= MAX_PUFFS)
				m_puffs.erase(m_puffs.begin());
			const float angle = Random01() * TWO_PI;
			const float speed = spread * (0.35f + 0.65f * Random01());
			Puff puff;
			// 中心を少し持ち上げる。地面の高さに置くと、板の下半分が床に刺さって切れて見える。
			puff.position = position +
				Vector3(std::cos(angle), 0.0f, std::sin(angle)) * (size * 0.25f * Random01()) +
				Vector3(0.0f, size * 0.35f, 0.0f);
			puff.velocity = push +
				Vector3(std::cos(angle) * speed, spread * (0.15f + 0.25f * Random01()), std::sin(angle) * speed);
			puff.size = size * (0.75f + 0.5f * Random01());
			puff.lifetime = lifetime * (0.8f + 0.4f * Random01());
			puff.alpha = alpha;
			// 少しずつ色を変えて、1色の塊に見えないようにする。
			puff.shade = 0.88f + 0.12f * Random01();
			// 煙の画像を回し、3種類から選ぶ。同じ形が並ぶと作り物に見える。
			puff.rotation = Random01() * TWO_PI;
			puff.spin = (Random01() - 0.5f) * 1.6f;
			const float pick = Random01();
			puff.tex = pick < 0.4f ? Fx::SmokeSoft : (pick < 0.75f ? Fx::SmokePuffy : Fx::SmokeWisp);
			m_puffs.push_back(puff);
		}
	}

	/**
	 * @brief 地面を走る衝撃の輪を出す。叩き付けや着地など、地面を強く打った瞬間に使う。
	 * @param center 輪の中心(地面の高さ)。
	 * @param radius 広がり切ったときの半径。
	 */
	void SpawnGroundRing(const Vector3& center, float radius, float lifetime, float alpha)
	{
		if (m_groundRings.size() >= MAX_RINGS)
			m_groundRings.erase(m_groundRings.begin());
		m_groundRings.push_back({ center, 0.0f, lifetime, radius, alpha });
	}

	/**
	 * @brief 咆哮の衝撃波を1つ出す。口元から画面に向いた輪が広がって消える。
	 * 咆哮の間、一定の間隔で出し続けると「声の圧」が波になって見える。
	 */
	void SpawnRoarRing(const Vector3& center, float radius, float lifetime, float alpha)
	{
		if (m_roarRings.size() >= MAX_RINGS)
			m_roarRings.erase(m_roarRings.begin());
		m_roarRings.push_back({ center, 0.0f, lifetime, radius, alpha });
	}

	/**
	 * @brief よだれを1滴垂らす。口元から糸を引いて伸び、切れて落ち、床に小さく広がって消える。
	 * @param mouth    垂れ始める場所(下あごの縁)。
	 * @param drift    落ちるときに引きずられる横の速さ(頭の動きの勢い)。
	 * @param size     しずくの大きさ(半径)。
	 * @param groundY  床の高さ。
	 */
	void SpawnDrip(const Vector3& mouth, const Vector3& drift, float size, float groundY)
	{
		if (m_drips.size() >= MAX_DRIPS)
			m_drips.erase(m_drips.begin());
		Drip drip;
		drip.anchor = mouth;
		drip.position = mouth;
		drip.velocity = drift;
		drip.size = size;
		drip.groundY = groundY;
		// 糸を引いて伸びている時間。滴ごとに少し変える。
		drip.hangSeconds = 0.30f + 0.25f * Random01();
		m_drips.push_back(drip);
	}

	void Update(float deltaSeconds)
	{
		if (deltaSeconds <= 0.0f)
			return;
		for (Drip& drip : m_drips)
		{
			drip.age += deltaSeconds;
			if (drip.landedAge >= 0.0f)
			{
				drip.landedAge += deltaSeconds;
				continue;
			}
			if (drip.age < drip.hangSeconds)
			{
				// 口元から糸を引いて、ゆっくり伸びる(重さで少しずつ速くなる)。
				const float t = drip.age / drip.hangSeconds;
				drip.position = drip.anchor + Vector3(0.0f, -drip.size * 3.5f * t * t, 0.0f);
				continue;
			}
			// 糸が切れて落ちる。
			drip.velocity.y -= DRIP_GRAVITY * deltaSeconds;
			drip.position += drip.velocity * deltaSeconds;
			if (drip.position.y <= drip.groundY)
			{
				drip.position.y = drip.groundY;
				drip.landedAge = 0.0f;
			}
		}
		m_drips.erase(
			std::remove_if(m_drips.begin(), m_drips.end(),
				[](const Drip& d) { return d.landedAge >= DRIP_PUDDLE_SECONDS || d.age > 6.0f; }),
			m_drips.end());
		// 空気の抵抗で速さを落とす。蹴り上げた直後だけ勢いよく広がり、すぐ漂う動きになる。
		const float drag = std::exp(-DUST_DRAG * deltaSeconds);
		for (Puff& puff : m_puffs)
		{
			puff.age += deltaSeconds;
			puff.velocity = puff.velocity * drag;
			// 細かい砂は舞い上がったまま、ゆっくり昇っていく。
			puff.velocity.y += DUST_RISE * deltaSeconds;
			puff.position += puff.velocity * deltaSeconds;
		}
		m_puffs.erase(
			std::remove_if(m_puffs.begin(), m_puffs.end(),
				[](const Puff& p) { return p.age >= p.lifetime; }),
			m_puffs.end());

		const auto ageRings = [deltaSeconds](std::vector<Ring>& rings)
		{
			for (Ring& ring : rings)
				ring.age += deltaSeconds;
			rings.erase(
				std::remove_if(rings.begin(), rings.end(),
					[](const Ring& r) { return r.age >= r.lifetime; }),
				rings.end());
		};
		ageRings(m_groundRings);
		ageRings(m_roarRings);
	}

	void Draw(const Matrix4x4& viewMatrix)
	{
		if (!m_initialized || IsEmpty())
			return;

		// --- 深度を比べる組: 地面の輪・土煙・よだれ ---
		m_batch.Begin(viewMatrix);
		const Vector3 groundX(1.0f, 0.0f, 0.0f);
		const Vector3 groundZ(0.0f, 0.0f, 1.0f);

		// 地面の輪。地面に寝かせたぼやけた輪が外へ広がり、内側に巻き上がった砂の帯を重ねる。
		for (const Ring& ring : m_groundRings)
		{
			const float t = std::clamp(ring.age / ring.lifetime, 0.0f, 1.0f);
			const float grow = Fx::EaseOut(t, 2.0f);
			const float radius = ring.radius * (0.15f + 0.95f * grow);
			const float fade = (1.0f - t) * (1.0f - t);
			const Vector3 center = ring.center + Vector3(0.0f, GROUND_RING_LIFT, 0.0f);
			const float spin = ring.radius * 0.01f + t * 0.4f;
			const float c = std::cos(spin), s = std::sin(spin);
			m_batch.Flat(center, (groundX * c + groundZ * s) * radius, (groundZ * c - groundX * s) * radius,
				Fx::WithAlpha(DustColor(), ring.alpha * DUST_DENSITY * fade), { Fx::RingSoft, 0.0f, 0.0f });
			m_batch.Flat(center + Vector3(0.0f, 0.1f, 0.0f), (groundX * s - groundZ * c) * (radius * 0.9f),
				(groundZ * s + groundX * c) * (radius * 0.9f),
				Fx::WithAlpha(DustColor(), ring.alpha * DUST_DENSITY * 0.6f * fade), { Fx::SmokeRing, 0.0f, 0.0f });
		}

		// 土煙。出た直後に一気に濃くなり、回りながら広がって薄れて消える。
		for (const Puff& puff : m_puffs)
		{
			const float t = std::clamp(puff.age / puff.lifetime, 0.0f, 1.0f);
			const float grow = Fx::EaseOut(t, 2.0f);
			// 画像の煙は縁が薄いので、円盤のときより少し大きく描いて同じ見た目の大きさにする。
			const float radius = puff.size * 1.35f * (0.35f + 0.65f * grow);
			const float fadeIn = std::min(1.0f, t * 8.0f);
			// 一様に薄めるのではなく、まだらに欠けて消える(ちぎれ)。濃さは最後まで少しだけ下げる。
			const float fadeOut = 1.0f - 0.4f * t;
			Color color = DustColor();
			color.x *= puff.shade;
			color.y *= puff.shade;
			color.z *= puff.shade;
			EffectBatch::Style style{ puff.tex, 0.0f, 0.0f };
			style.erode = t;
			style.distort = 0.05f;
			style.phase = puff.rotation * 13.0f + puff.age * 0.9f;
			m_batch.Sprite(puff.position, radius, puff.rotation + puff.spin * puff.age,
				Fx::WithAlpha(color, puff.alpha * DUST_DENSITY * fadeIn * fadeOut), style);
		}

		// よだれ。糸を引いている間は口元からしずくまで細い粒を並べ、落ちている間は短い尾を引く。
		// 床に着いたら薄く広がって消える。光らないので半透明。
		const EffectBatch::Style slimeStyle{ Fx::Glow, 0.0f, 0.0f };
		for (const Drip& drip : m_drips)
		{
			const Color slime = Fx::WithAlpha(DripColor(), DRIP_ALPHA);
			if (drip.landedAge >= 0.0f)
			{
				const float t = std::clamp(drip.landedAge / DRIP_PUDDLE_SECONDS, 0.0f, 1.0f);
				const float r = drip.size * (1.2f + 1.3f * std::sqrt(t));
				m_batch.Flat(drip.position + Vector3(0.0f, GROUND_RING_LIFT, 0.0f), groundX * r, groundZ * r,
					Fx::WithAlpha(DripColor(), DRIP_ALPHA * 0.8f * (1.0f - t)), slimeStyle);
				continue;
			}
			const bool hanging = drip.age < drip.hangSeconds;
			const Vector3 tailEnd = hanging
				? drip.anchor
				: drip.position - drip.velocity * 0.035f;
			// 糸は1本の細長い板で描く(以前は粒を5つ並べていた)。
			m_batch.Stretched(drip.position, tailEnd, drip.size * 0.45f, slime, { Fx::Streak, 0.0f, 0.0f });
			m_batch.Sprite(drip.position, drip.size * 1.1f, 0.0f, slime, slimeStyle);
		}
		m_batch.Flush(true);

		// --- 深度を比べない組: 咆哮の衝撃波 ---
		// 広がるほど薄くなる。白い輪にすると光って見えるので、空気のゆがみに近い淡い色にし、
		// 半分だけ加算にして「空気が震えて明るくなった」程度に留める。
		if (!m_roarRings.empty())
		{
			m_batch.Begin(viewMatrix);
			for (const Ring& ring : m_roarRings)
			{
				const float t = std::clamp(ring.age / ring.lifetime, 0.0f, 1.0f);
				const float grow = Fx::EaseOut(t, 3.0f);
				const float radius = ring.radius * (0.10f + 0.95f * grow);
				const float fade = (1.0f - t) * (1.0f - t);
				m_batch.Sprite(ring.center, radius, 0.0f,
					Fx::WithAlpha(RoarColor(), ring.alpha * fade), { Fx::RingSoft, 0.5f, 0.0f });
				m_batch.Sprite(ring.center, radius * 0.97f, t * 0.6f,
					Fx::WithAlpha(RoarColor(), ring.alpha * 0.5f * fade), { Fx::RingThin, 0.5f, 0.0f });
			}
			m_batch.Flush(false);
		}
	}

private:
	struct Puff
	{
		Vector3 position{};
		Vector3 velocity{};
		float age = 0.0f;
		float lifetime = 1.0f;
		float size = 1.0f;
		float alpha = 0.5f;
		float shade = 1.0f;
		float rotation = 0.0f;
		float spin = 0.0f;
		int tex = Fx::SmokeSoft;
	};
	struct Drip
	{
		Vector3 anchor{};
		Vector3 position{};
		Vector3 velocity{};
		float age = 0.0f;
		float hangSeconds = 0.35f;
		float size = 1.0f;
		float groundY = 0.0f;
		float landedAge = -1.0f; ///< 床に着いてからの時間(負なら落ちている途中)
	};
	struct Ring
	{
		Vector3 center{};
		float age = 0.0f;
		float lifetime = 0.5f;
		float radius = 10.0f;
		float alpha = 0.5f;
	};

	static Color WithAlpha(Color color, float alpha)
	{
		color.w = std::clamp(alpha, 0.0f, 1.0f);
		return color;
	}

	// 毎回同じ並びになる簡単な乱数。撮影で同じ場面を何度でも再現できるよう、時刻や乱数の種を使わない。
	float Random01()
	{
		m_random ^= m_random << 13;
		m_random ^= m_random >> 17;
		m_random ^= m_random << 5;
		return static_cast<float>(m_random & 0xFFFFFF) / static_cast<float>(0x1000000);
	}

	static constexpr float TWO_PI = 6.2831853f;
	static constexpr std::size_t MAX_PUFFS = 220;
	static constexpr std::size_t MAX_RINGS = 8;
	static constexpr std::size_t MAX_DRIPS = 12;
	// 土煙1粒=1枚、輪1つ=2枚、しずく1つ=2枚。
	static constexpr std::size_t MAX_QUADS = MAX_PUFFS + MAX_RINGS * 2 * 2 + MAX_DRIPS * 2 + 8;
	// よだれ。重力はワールドの長さ(1m 約10)で約9.8m/s²。床の染みが消えるまでの時間。
	static constexpr float DRIP_GRAVITY = 98.0f;
	static constexpr float DRIP_PUDDLE_SECONDS = 1.6f;
	static constexpr float DRIP_ALPHA = 0.85f;
	// 濁った薄い黄緑のよだれ。床(明るい灰色)の上でも見えるよう少し濃くする。
	static Color DripColor() { return Color(0.78f, 0.80f, 0.62f, 1.0f); }
	// 速さが1秒で約 e^-3.5 ≒ 3% まで落ちる。
	static constexpr float DUST_DRAG = 3.5f;
	static constexpr float DUST_RISE = 6.0f;
	// 床と同じ高さに置くと床とちらつくので、少しだけ浮かせる。
	static constexpr float GROUND_RING_LIFT = 0.4f;
	// 土の色。明るい灰色のマス目の床の上で見えるよう、床より暗く茶色に寄せる
	// (初めは床に近い明るい灰色(0.66, 0.61, 0.53)にしていて、撮影で床に溶けて見えなかった)。
	static Color DustColor() { return Color(0.50f, 0.42f, 0.32f, 1.0f); }
	// 土煙と地面の輪の濃さの倍率。出す側が渡す濃さはそのままに、全体の見え方をここで合わせる。
	static constexpr float DUST_DENSITY = 1.6f;
	static Color RoarColor() { return Color(0.90f, 0.90f, 0.86f, 1.0f); }

	std::vector<Puff> m_puffs;
	std::vector<Ring> m_groundRings;
	std::vector<Ring> m_roarRings;
	std::vector<Drip> m_drips;
	EffectBatch m_batch;
	uint32_t m_random = 0x9E3779B9u;
	bool m_initialized = false;
};
