//----------------------------------------------------------------------------
//! @file   CombatAttackTable.h
//! @brief  このゲームで使う攻撃の時間、威力、範囲と、攻撃の種類ごとのデータをまとめた表
//! @detail 攻撃の予兆・判定・硬直の長さは、敵AIの状態の長さと戦闘の当たり判定の両方から参照します。
//!         値が食い違うと予備動作を見てから回避する読み合いが成り立たないため、値はこのファイルだけで定義します。
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <array>
#include <filesystem>
#include <iostream>
#include <string>
#include <system_error>
#include <vector>
#include "../DX11_3D_Game/CombatDesign.h"

namespace Combat
{
namespace Tuning
{
//============================================================================
//! @name 体力
//============================================================================
//!@{

//! プレイヤーの最大体力
//! 敵の攻撃のダメージ (叩き付け 10、薙ぎ払い 14 など) は、平均して約10回の被弾で倒れる大きさにしてある
//! 初めて遊ぶ人は負けることが多く、2〜3回目で勝てる強さを狙い、腕前を変えた自動のプレイヤー (AutoPlayer.h) の勝率で決めた
inline constexpr float PLAYER_MAX_HP = 100.0f;

//! 敵の最大体力。読み合いを何度も繰り返す長さの戦闘にするため、プレイヤーの体力と切り離して大きくする
//! 自動のプレイヤー (AutoPlayer.h) に戦わせると、腕前によらず与ダメージは毎秒約13になり、1500 なら勝つ試合が約2分になる
//! 審査会や展示で1人が2〜3回続けて遊べる長さにするため、2000 (勝つ試合で約2分半) から減らした
inline constexpr float ENEMY_MAX_HP = 1500.0f;

//!@}
//============================================================================
//! @name 回復できる体力 (体力バーの赤い部分)
//============================================================================
//!@{

//! 被弾してから赤い部分の回復が始まるまでの時間（秒）。被弾で減った体力の一部を赤く残し、時間が経つと実際に回復する
inline constexpr float PLAYER_RECOVERY_DELAY_SECONDS = 1.5f;

//! 赤い部分が回復する速さ（体力/秒）。モンスターハンターワールドの自然回復 (1.5秒ごとに体力1、最大体力100) と同じ速さ
inline constexpr float PLAYER_RECOVERY_PER_SECOND = 1.0f / 1.5f;

//! 被ダメージのうち赤い部分 (回復できる分) になる割合。公式の数値が見つからないため仮の値で、デバッグ表示の「戦闘」タブで変えて試せる
inline constexpr float PLAYER_RECOVERABLE_RATIO = 0.5f;

//!@}
//============================================================================
//! @name プレイヤーの攻撃の威力
//============================================================================
//!@{

//! 弱攻撃1段のダメージ。攻撃の時間はコンボの段ごとに違うため、PlayerComboStepOf で取得する PlayerComboStep に持たせる
//! 弱攻撃は出が速く、回避ですぐ切り上げられる代わりに1発を軽くし、手数で削る技にする
//! 審査会で「弱攻撃が遅く、強攻撃と差がない」と指摘されたため、出を速めて 25 から下げた (3段で毎秒約40)
inline constexpr int PLAYER_WEAK_DAMAGE = 20;

//! 強攻撃1段のダメージ
//! 強攻撃は振りかぶりが長く、振り始めると回避で取り消せない代わりに、当てたときの見返りを大きくする (3段で毎秒約55)
inline constexpr int PLAYER_HEAVY_DAMAGE = 60;

//! 強攻撃の硬直のうち、回避で切り上げられない始めの時間（秒）。弱攻撃の硬直は始めから切り上げられる
//! 強攻撃を空振りしたときに、敵の反撃を受ける危険を残すため
inline constexpr float PLAYER_HEAVY_RECOVERY_CANCEL_DELAY = 0.20f;

//!@}

//--------------------------------------------------------------
//! 敵の攻撃クリップ (dragon_attack.dae) のうち、再生する区間と攻撃判定を出す区間
//! @detail 長さ 1.71 秒のクリップの計測値は次のとおりです (単位はクリップの秒)。
//!           0.00〜0.90 頭を上げて構える (予兆)
//!           0.90〜1.10 一気に振り下ろす (最速は1.00秒付近)
//!           1.05〜1.10 頭が地面に到達する。当たる瞬間
//!           1.10〜1.30 頭を地面に着けたまま
//!           1.30〜1.71 頭を戻す (隙)
//!         攻撃判定は振り下ろしの前後だけに出し、残りを振り抜きと硬直 (反撃の機会) に回します。
//!         敵の攻撃クリップは1本だけなので、種類ごとに再生速度と使う区間を変えて、速い噛みつきと遅い薙ぎ払いを作ります。
//!         アニメーションもこの区間で再生し、見えている振り下ろしと実際に当たる瞬間を一致させます。
//--------------------------------------------------------------
struct EnemyAttackClip
{
    //--------------------------------------------------------------
    //! @name 区間と再生速度
    //--------------------------------------------------------------
    //!@{

    float clipStart = 0.0f;    //!< 再生を始める位置（クリップの秒）
    float hitStart = 0.0f;     //!< 攻撃判定が出始める位置（クリップの秒）
    float impact = 0.0f;       //!< ダメージが出る瞬間（クリップの秒）
    float hitEnd = 0.0f;       //!< 攻撃判定が消える位置（クリップの秒）
    float clipEnd = 0.0f;      //!< 再生を終える位置（クリップの秒）
    float playbackRate = 1.0f; //!< 再生速度。1 はクリップ本来の速さ

    //! クリップを再生し終えた後、さらに動かずに硬直する時間（秒）
    float extraRecoverySeconds = 0.0f;

    //!@}
    //--------------------------------------------------------------
    //! @name 区間の長さの計算
    //--------------------------------------------------------------
    //!@{

    //  予兆の長さ（秒）を求める
    constexpr float WindupSeconds() const { return (hitStart - clipStart) / playbackRate; }

    //  攻撃判定が出ている長さ（秒）を求める
    constexpr float ActiveSeconds() const { return (hitEnd - hitStart) / playbackRate; }

    //  攻撃判定が消えてから動けるようになるまでの隙の長さ（秒）を求める
    constexpr float RecoverySeconds() const
    {
        return (clipEnd - hitEnd) / playbackRate + extraRecoverySeconds;
    }

    //  攻撃判定が出始めてからダメージが出るまでの長さ（秒）を求める
    constexpr float FirstHitSeconds() const { return (impact - hitStart) / playbackRate; }

    //  クリップを再生している長さ（秒）を求める。予兆、判定、戻りの合計で、extraRecoverySeconds は含まない
    constexpr float ClipPlaySeconds() const { return (clipEnd - clipStart) / playbackRate; }

    //!@}
};

//============================================================================
//! @name 敵の攻撃クリップの区間
//============================================================================
//!@{

//! 叩き付け。等速で、振り下ろしの手前から地面に着いた直後までを判定にする
inline constexpr EnemyAttackClip ENEMY_SLAM_CLIP{ 0.00f, 0.98f, 1.06f, 1.18f, 1.71f, 1.00f, 0.55f };

//! 噛みつき。1.5倍速で、構えを飛ばして0.45秒から再生し、判定も短い
inline constexpr EnemyAttackClip ENEMY_BITE_CLIP{ 0.45f, 0.98f, 1.04f, 1.16f, 1.60f, 1.50f, 0.10f };

//! 薙ぎ払い。等速で、隙が最大。判定は横へ振り抜く分だけ少し長い0.13秒
//! 0.8倍速 (予兆1.19秒) では遊んだ人にほとんど見てから転がって避けられたため、等速 (予兆0.95秒) にした
inline constexpr EnemyAttackClip ENEMY_SWEEP_CLIP{ 0.00f, 0.95f, 1.08f, 1.15f, 1.71f, 1.00f, 0.90f };

//!@}
//============================================================================
//! @name 叩き付けの時間と威力 (標準。予兆が長く、隙も大きい)
//============================================================================
//!@{

//! 叩き付けの予兆（秒）。クリップの区間から求めた0.98秒。敵AIの溜めの状態の長さと必ず一致させる
//! 攻撃判定が予備動作のアニメーションより先に出ると、予兆を見てから回避するか踏み込むかを決める読み合いが成り立たない
inline constexpr float ENEMY_ANTICIPATION = ENEMY_SLAM_CLIP.WindupSeconds();

//! 叩き付けの攻撃判定の長さ（秒）。クリップの区間から求めた0.20秒
inline constexpr float ENEMY_ACTIVE = ENEMY_SLAM_CLIP.ActiveSeconds();

//! 叩き付けの隙（秒）。クリップの区間から求めた1.08秒
inline constexpr float ENEMY_RECOVERY = ENEMY_SLAM_CLIP.RecoverySeconds();

//! 叩き付けの後、次の行動までの待ち（秒）
inline constexpr float ENEMY_COOLDOWN = 1.15f;

inline constexpr int ENEMY_DAMAGE = 10;    //!< 叩き付けのダメージ

//! 叩き付けの攻撃判定が届く距離。敵AIが攻撃を決める距離 (enemy.h の ATTACK_DISTANCE、32) とは別の値
//! 前転の移動距離 (34) を使えば1回で間合いの外へ出られる距離にして、予兆を見て距離を取る選択を成り立たせる
inline constexpr float ENEMY_HIT_RANGE = 42.0f;

//! 攻撃判定が出始めてから、叩き付けが地面に当たってダメージが出るまでの時間（秒）
inline constexpr float ENEMY_FIRST_HIT_TIME = ENEMY_SLAM_CLIP.FirstHitSeconds();

//! 怒っている間の叩き付けの2連で、右の前脚の判定が消えてから左の前脚の判定が出るまでの時間（秒）
//! 1発目を前転でくぐった後、前転の無敵が切れてから2発目へ反応できる長さにする
inline constexpr float ENEMY_SLAM_COMBO_GAP = 0.50f;

//! 2連の2発目の判定が出る前に、左の前脚を振り上げて見せる時間（秒）
//! ENEMY_SLAM_COMBO_GAP との差の 0.05 秒は、1発目を振り下ろした後の姿勢を見せる長さ
inline constexpr float ENEMY_SLAM_COMBO_SECOND_WINDUP = 0.45f;

//!@}
//============================================================================
//! @name 噛みつきの時間と威力 (速い。予兆が短く、隙も小さい)
//============================================================================
//!@{

//! 噛みつきの予兆（秒）。クリップの区間から求めた0.35秒。様子見を続ける相手を突く役割
inline constexpr float ENEMY_BITE_ANTICIPATION = ENEMY_BITE_CLIP.WindupSeconds();

//! 噛みつきの攻撃判定の長さ（秒）。クリップの区間から求めた0.12秒
inline constexpr float ENEMY_BITE_ACTIVE = ENEMY_BITE_CLIP.ActiveSeconds();

//! 噛みつきの隙（秒）。クリップの区間から求めた0.39秒。隙が小さく、反撃を欲張ると次の攻撃を受ける
inline constexpr float ENEMY_BITE_RECOVERY = ENEMY_BITE_CLIP.RecoverySeconds();

//! 噛みつきの後、次の行動までの待ち（秒）
inline constexpr float ENEMY_BITE_COOLDOWN = 0.95f;

inline constexpr int ENEMY_BITE_DAMAGE = 7;    //!< 噛みつきのダメージ

//! 噛みつきの攻撃判定が届く距離。射程が短く、距離を取っていれば当たらない
inline constexpr float ENEMY_BITE_HIT_RANGE = 34.0f;

//! 攻撃判定が出始めてから、噛みつきのダメージが出るまでの時間（秒）
inline constexpr float ENEMY_BITE_FIRST_HIT_TIME = ENEMY_BITE_CLIP.FirstHitSeconds();

//!@}
//============================================================================
//! @name 薙ぎ払いの時間と威力 (遅い。予兆が非常に長く、隙が最大)
//============================================================================
//!@{

//! 薙ぎ払いの予兆（秒）。クリップの区間から求めた1.19秒。見えたら必ず回避し、大きく反撃できる役割
inline constexpr float ENEMY_SWEEP_ANTICIPATION = ENEMY_SWEEP_CLIP.WindupSeconds();

//! 薙ぎ払いの攻撃判定の長さ（秒）。クリップの区間から求めた0.25秒
inline constexpr float ENEMY_SWEEP_ACTIVE = ENEMY_SWEEP_CLIP.ActiveSeconds();

//! 薙ぎ払いの隙（秒）。クリップの区間から求めた1.46秒
inline constexpr float ENEMY_SWEEP_RECOVERY = ENEMY_SWEEP_CLIP.RecoverySeconds();

//! 薙ぎ払いの後、次の行動までの待ち（秒）
inline constexpr float ENEMY_SWEEP_COOLDOWN = 1.30f;

inline constexpr int ENEMY_SWEEP_DAMAGE = 14;    //!< 薙ぎ払いのダメージ

//! 薙ぎ払いの攻撃判定が届く距離。射程が広く、回避せずに距離を取るだけでは避けきれない
inline constexpr float ENEMY_SWEEP_HIT_RANGE = 55.0f;

//! 攻撃判定が出始めてから、薙ぎ払いのダメージが出るまでの時間（秒）
inline constexpr float ENEMY_SWEEP_FIRST_HIT_TIME = ENEMY_SWEEP_CLIP.FirstHitSeconds();

//!@}
//============================================================================
//! @name 尾回転の時間と範囲 (体ごと半回転して尾で側面と背後を薙ぐ)
//============================================================================
//!@{

//! 尾回転の予兆（秒）。見えてから離れるか懐へ入るかを選べる長さ
//! 1.15、1.00 では遊んだ人にほとんど見てから転がって避けられたため、叩き付け (0.98) より短い 0.80 にした
inline constexpr float ENEMY_SPIN_ANTICIPATION = 0.80f;

//! 半回転1回の長さ（秒）。半回転を ENEMY_SPIN_TURN_BEATS の拍に分け、対角の2本の足を交互に踏み替えながら回る
//! 0.80 では回転が遅く感じられたため、0.60 に縮めた (毎秒300°)。専用モーションはこの長さへ縮めて再生する
//! 半回転2回のときは、攻撃判定の時間もその分だけ長くなる
inline constexpr float ENEMY_SPIN_HALF_TURN_SECONDS = 0.60f;

//! 半回転を分ける拍の数 (歩数)。1拍で対角の2本を踏み替え、体は 180/拍数 度回る
inline constexpr int ENEMY_SPIN_TURN_BEATS = 4;

//! 体の回転のうち、拍ごとに浮いている足を運ぶ間に回る分の割合。残りは半回転全体でなめらかに回る分
inline constexpr float ENEMY_SPIN_TURN_PULSE_SHARE = 0.65f;

//! 半回転と半回転の間で止まる一拍の長さ（秒）。2回目の溜め直しの長さでもある
//! 一続きに回すとどこで止まるかが読めないため、半回転、一拍おいて構え直す、もう半回転、の順にして、終わりかもう一度来るかを見る間を作る
//! 止まる、尾を引き寄せて溜め直す、振る、の流れが見て取れる長さにする。前半0.15秒で振り抜いた形から戻り、0.15〜0.50秒で溜め直し、残りは溜めたまま待つ
inline constexpr float ENEMY_SPIN_PAUSE_SECONDS = 0.60f;

//! 半回転1回のときの攻撃判定の長さ（秒）
inline constexpr float ENEMY_SPIN_ACTIVE = ENEMY_SPIN_HALF_TURN_SECONDS;

//! 1回の尾回転で回る半回転の最大数。回転数 (1か2) は攻撃ごとに敵AIで決める
inline constexpr int ENEMY_SPIN_MAX_HALF_TURNS = 2;

//! 回り切った後の隙（秒）。半回転1回なら背中を向けているため、隙を長く取り、側面や背後へ反撃できるようにする
inline constexpr float ENEMY_SPIN_RECOVERY = 1.05f;

//! 尾回転の後、次の行動までの待ち（秒）
inline constexpr float ENEMY_SPIN_COOLDOWN = 1.40f;

inline constexpr int ENEMY_SPIN_DAMAGE = 12;    //!< 尾回転のダメージ

//! 尾の届く距離。薙ぎ払い (55) とほぼ同じ長さ
inline constexpr float ENEMY_SPIN_HIT_RANGE = 52.0f;

//! 尾が当たらない懐の距離。これより近いと尾は頭上を通る。離れる以外に踏み込む選択を残すため
inline constexpr float ENEMY_SPIN_MIN_HIT_RANGE = 16.0f;

//! 攻撃判定が出始めてからダメージが出るまでの時間（秒）。尾が通り過ぎる瞬間だけ当たるよう、回転の始まりから判定を見る
inline constexpr float ENEMY_SPIN_FIRST_HIT_TIME = 0.0f;

//! 尾の通り道の幅。基準の向きからの片側角度（ラジアン、約40度）。細い尾なので、ほかの攻撃より狭い
inline constexpr float ENEMY_SPIN_HIT_HALF_ANGLE = 0.70f;

//! 回転中の移動の速さ（単位/秒）。大きいと体ごと突っ込む攻撃に見えるため、回りながら少し流れる程度にする
inline constexpr float ENEMY_SPIN_LUNGE_SPEED = 18.0f;

//! 半回転のうち、軽く跳んで4本の足を地面から離す区間の始まり (半回転の進み 0〜1)。尾回転の専用モーションが無いモデルだけで使う
//! 足を地面に着けたまま速く回すと、足が床の上で体と一緒に回って滑って見えるため、回り始めと回り終わりのゆっくりの所だけ足を着け、速い所は跳んで空中で回る
//! 回りながらの移動も、足が地面に着いていないこの区間にだけ付ける
//! 専用モーションがあるモデルは跳ばず、回る内側の後ろ足を地面に着けたまま、その指の付け根を中心に回る。軸足が床を滑らないよう、回りながらの移動もしない
inline constexpr float ENEMY_SPIN_HOP_START = 0.16f;

//! 半回転のうち、跳んでいる区間の終わり (半回転の進み 0〜1)
inline constexpr float ENEMY_SPIN_HOP_END = 0.84f;

//! 尾回転の専用モーションのクリップ (tools/blender_make_wyvern_tail_spin.py) を作ったときの、区切りごとの長さ（クリップの秒）
//! クリップはこの長さで作ってあり、再生するときに上の溜め・半回転・隙・一拍の実際の長さへ伸び縮みさせる (Combat::EnemySpinClipSeconds)
//! 上の長さを変えてもクリップを作り直さずに済むよう、クリップの区切りは別に持つ
inline constexpr float ENEMY_SPIN_CLIP_WINDUP_SECONDS = 1.15f;      //!< 溜め
inline constexpr float ENEMY_SPIN_CLIP_HALF_TURN_SECONDS = 0.80f;   //!< 半回転1回
inline constexpr float ENEMY_SPIN_CLIP_RECOVERY_SECONDS = 1.05f;    //!< 半回転1回の隙
inline constexpr float ENEMY_SPIN_CLIP_PAUSE_SECONDS = 0.60f;       //!< 半回転と半回転の間の一拍

//! 尾で薙がれたプレイヤーの吹き飛ばしの初速（単位/秒）。横へ大きく飛ばす
inline constexpr float ENEMY_SPIN_KNOCKBACK_SPEED = 360.0f;

//! 尾で薙がれたプレイヤーが飛ばされている時間（秒）
inline constexpr float ENEMY_SPIN_KNOCKBACK_SECONDS = 0.48f;

//!@}
//============================================================================
//! @name 近接攻撃の選び方 (重み)
//! @detail 候補ごとに重みを決め、重みに比例した確率で選ぶ。重みは基本値に状況の倍率を掛けて求める
//!         直前と同じ攻撃は選ばない。最近よく出した攻撃ほど重みを下げ、同じ攻撃ばかりにならないようにする
//============================================================================
//!@{

//! 基本の重み。尾回転は危ない向きが他と逆の攻撃のため、出過ぎないよう少し低くする
inline constexpr float ENEMY_PICK_WEIGHT_SLAM = 1.0f;
inline constexpr float ENEMY_PICK_WEIGHT_SWEEP = 1.0f;
inline constexpr float ENEMY_PICK_WEIGHT_TAIL_SPIN = 0.8f;
inline constexpr float ENEMY_PICK_WEIGHT_BITE = 1.0f;

//! 叩き付けが届かない距離 (ENEMY_HIT_RANGE より遠い) での叩き付けの倍率。届かない攻撃は出しにくくする
inline constexpr float ENEMY_PICK_SLAM_OUT_OF_RANGE_SCALE = 0.4f;

//! 叩き付けが届かない距離での薙ぎ払いの倍率。この距離で届く正面の攻撃は薙ぎ払いだけのため
inline constexpr float ENEMY_PICK_SWEEP_FAR_SCALE = 1.8f;

//! 走っている相手への薙ぎ払いの倍率。射程が広く、動き回る相手を捉えやすい
inline constexpr float ENEMY_PICK_SWEEP_RUNNING_SCALE = 1.5f;

//! 止まっている相手への噛みつきの倍率。予兆が短い攻撃で、足を止めて様子を見る相手を咎める
inline constexpr float ENEMY_PICK_BITE_IDLE_SCALE = 1.6f;

//! 尾回転の当たらない懐 (ENEMY_SPIN_MIN_HIT_RANGE より近い) での尾回転の倍率
//! 0 にはしない。近ければ必ず安全になると、踏み込むだけで済んでしまうため
inline constexpr float ENEMY_PICK_SPIN_TOO_CLOSE_SCALE = 0.5f;

//! 怒っている間の叩き付けの倍率。怒っている間は2連になり、最も見せたい攻撃になる
inline constexpr float ENEMY_PICK_SLAM_RAGE_SCALE = 1.4f;

//! 近い相手へ火球と突進を出す重み。離れた相手への攻撃の待ち時間が明けているときだけ候補に入れる
//! 離れたときにしか出さないと「近くにいれば火球と突進は来ない」と覚えられるため、低い重みで混ぜる
inline constexpr float ENEMY_PICK_WEIGHT_CLOSE_FIREBALL = 0.3f;
inline constexpr float ENEMY_PICK_WEIGHT_CLOSE_CHARGE = 0.3f;

//! 火球をその場で吐いてよい最も近い距離。これより近い相手には、後ろへ飛び退いて間合いを取ってから吐く
//! 火球は口から相手の足元へ吐くため、相手が口より手前 (顎の下) にいると狙いが後ろ向きになり、首を曲げられる角度で止められて前へ外れる
//! ワイバーンの口は中心から約 38.5 (この表の距離の単位) にあり、口より少し先にいて爆発が届く距離にする
inline constexpr float ENEMY_CLOSE_FIREBALL_MIN_DISTANCE = 45.0f;

//! 飛び退いてから火球を吐くときに、下がって取る距離
//! 飛び退いた後の予兆の間にもう一度懐へ踏み込めば、顎の下になって外せる。予兆を見て踏み込む避け方として残す
inline constexpr float ENEMY_CLOSE_FIREBALL_STAND_DISTANCE = 52.0f;

//! 最近出した攻撃の重みを下げる強さ。重みを 1 / (1 + 強さ × 最近の回数) 倍にする
inline constexpr float ENEMY_PICK_RECENT_PENALTY = 0.8f;

//! 攻撃を1回選ぶごとに、最近の回数を何倍に減らすか。小さいほど早く忘れる
inline constexpr float ENEMY_PICK_RECENT_DECAY = 0.5f;

//! しばらく出していない攻撃の重みを上げる強さ。最後に出してから攻撃を何回出したかを数え、
//! ENEMY_PICK_WAIT_GRACE 回を超えた分 (最大 ENEMY_PICK_WAIT_MAX 回分) だけ重みを (1 + 強さ × 回数) 倍にする
//! 重みの低い尾回転や近くでの火球が、1回の戦闘で一度も出ないことを防ぐ。初めて遊ぶ人にも竜の技をひと通り見せるため
inline constexpr float ENEMY_PICK_WAIT_GAIN = 0.6f;
inline constexpr int ENEMY_PICK_WAIT_GRACE = 2;
inline constexpr int ENEMY_PICK_WAIT_MAX = 8;

//!@}
//============================================================================
//! @name 離れた相手への攻撃の選び方
//============================================================================
//!@{

//! この距離より離れていたら、近接攻撃ではなく火球と突進から選ぶ
//! どちらも撃った瞬間、走り出した瞬間に向きが決まり、それ以上は追いかけない。横へ避ければ外れ、突進は相手を通り過ぎる
inline constexpr float ENEMY_RANGED_MIN_DISTANCE = 55.0f;

//! 様子見を待たずに、すぐ離れた相手への攻撃を選ぶ距離。逃げ回る相手への対処
inline constexpr float ENEMY_RANGED_FAR_DISTANCE = 85.0f;

//! 接近中に近づけない時間がこの長さ（秒）を超えたら、離れた相手への攻撃へ切り替える
inline constexpr float ENEMY_RANGED_APPROACH_SECONDS = 0.9f;

//!@}
//============================================================================
//! @name 火球の時間と範囲 (吐いた瞬間にプレイヤーがいた場所へ吐く)
//============================================================================
//!@{

//! 火球の予兆（秒）。首を持ち上げて口に火を溜める。口の火が大きくなるので、吐く直前に横へずれるか前転すれば外れる
inline constexpr float ENEMY_FIREBALL_ANTICIPATION = 0.95f;

//! 火球を吐く攻撃判定の時間（秒）
inline constexpr float ENEMY_FIREBALL_ACTIVE = 0.18f;

//! 火球を吐いた後の隙（秒）
inline constexpr float ENEMY_FIREBALL_RECOVERY = 0.85f;

//! 火球の後、次の行動までの待ち（秒）
inline constexpr float ENEMY_FIREBALL_COOLDOWN = 1.20f;

inline constexpr int ENEMY_FIREBALL_DAMAGE = 9;    //!< 火球のダメージ

//! 予兆のうち、向き直りを止める位置の割合。最後の25%の間に動いた分だけ狙いが逸れる
inline constexpr float ENEMY_FIREBALL_AIM_LOCK_RATIO = 0.75f;

//! 火球が届くまでの目安の時間（秒）。口から狙った地面までの距離をこの時間で割って、火球の速さにする (EnemyFireballSpeedOf)
//! どの距離でも同じ速さにすると、口の先にいる相手にはすぐ着弾して飛んでくる火球に見えず、離れた相手には遅く見える
inline constexpr float ENEMY_FIREBALL_FLIGHT_SECONDS = 0.42f;

//! 火球の最も遅い速さ（単位/秒）。口の先の相手までは約44のため、約0.37秒で届く
inline constexpr float ENEMY_FIREBALL_MIN_SPEED = 120.0f;

//! 火球の最も速い速さ（単位/秒）。距離84以上でこの速さになり、100なら0.5秒、200なら1秒で届く
inline constexpr float ENEMY_FIREBALL_MAX_SPEED = 200.0f;

//! 火球の当たり判定の半径
inline constexpr float ENEMY_FIREBALL_RADIUS = 4.0f;

//! 着弾したときの爆発の半径。前転 (34) 1回で外へ出られる大きさ
inline constexpr float ENEMY_FIREBALL_EXPLOSION_RADIUS = 14.0f;

//! 正面から左右へ曲げて吐ける片側の角度（ラジアン、約35度）。首より外へ曲げると口と関係ない向きへ飛んで見えるため、真横のプレイヤーへは吐かない
inline constexpr float ENEMY_FIREBALL_MAX_AIM_ANGLE = 0.61f;

//! 火球が飛んでいられる最長の時間（秒）。外れて壁の外へ飛んだ火球を消すため
inline constexpr float ENEMY_FIREBALL_LIFETIME = 2.5f;

//! 火球を受けたプレイヤーの吹き飛ばしの初速（単位/秒）
inline constexpr float ENEMY_FIREBALL_KNOCKBACK_SPEED = 260.0f;

//! 火球を受けたプレイヤーが飛ばされている時間（秒）
inline constexpr float ENEMY_FIREBALL_KNOCKBACK_SECONDS = 0.40f;

//!@}
//============================================================================
//! @name 突進の時間と範囲 (向きを決めて一直線に走る)
//============================================================================
//!@{

//! 突進の予兆（秒）。頭を下げて地面を掻く。走り出したら曲がらず、相手を通り過ぎて止まる
inline constexpr float ENEMY_CHARGE_ANTICIPATION = 1.00f;

//! 走っている攻撃判定の時間（秒）
inline constexpr float ENEMY_CHARGE_ACTIVE = 0.95f;

//! 止まった後の隙（秒）。止まったときは背中を向けているため、反撃の機会になる
inline constexpr float ENEMY_CHARGE_RECOVERY = 1.10f;

//! 突進の後、次の行動までの待ち（秒）
inline constexpr float ENEMY_CHARGE_COOLDOWN = 1.40f;

inline constexpr int ENEMY_CHARGE_DAMAGE = 13;    //!< 突進のダメージ

//! 予兆のうち、向き直りを止める位置の割合。最後の20%に入った時点で走り出す向きが決まる
inline constexpr float ENEMY_CHARGE_AIM_LOCK_RATIO = 0.80f;

//! 走る速さ（単位/秒）。接近 (84) の2倍強で、0.95秒で約175進む。闘技場の半径は300
inline constexpr float ENEMY_CHARGE_SPEED = 185.0f;

//! 走り出してから最高速に達するまでの時間（秒）。いきなり最高速にすると、溜めから瞬間移動したように見えるため
inline constexpr float ENEMY_CHARGE_ACCEL_SECONDS = 0.18f;

//! 走り終えてから滑って止まるまでの時間（秒）。隙の前半にあたる
inline constexpr float ENEMY_CHARGE_SKID_SECONDS = 0.45f;

//! 突進が当たる距離。敵とプレイヤーは体の球で押し離されるため、その距離より短いと当たらない。噛みつき (34) より少しだけ長くする
inline constexpr float ENEMY_CHARGE_HIT_RANGE = 36.0f;

//! 当たる範囲の片側角度（ラジアン、約70度）。体そのものがぶつかる攻撃なので、正面寄りの体の幅だけにする
inline constexpr float ENEMY_CHARGE_HIT_HALF_ANGLE = 1.22f;

//! 突進を受けたプレイヤーの吹き飛ばしの初速（単位/秒）
inline constexpr float ENEMY_CHARGE_KNOCKBACK_SPEED = 440.0f;

//! 突進を受けたプレイヤーが飛ばされている時間（秒）
inline constexpr float ENEMY_CHARGE_KNOCKBACK_SECONDS = 0.55f;

//! 突進を選ぶ最大の距離。走る距離は走りで約165、滑りで約28のため、これより遠いと届かずに手前で止まる。これより遠い相手には火球を吐く
//! 走って逃げる相手 (走りの速さ45) が予兆と走りの約2秒で約90離れても届く距離
inline constexpr float ENEMY_CHARGE_MAX_DISTANCE = 130.0f;

//! 壁にぶつかったときに隙へ足すよろめきの時間（秒）。壁際へ誘って避けると大きな隙になる
inline constexpr float ENEMY_CHARGE_WALL_STUN_SECONDS = 1.10f;

//!@}
//============================================================================
//! @name 攻撃中の踏み込みの速さ（単位/秒）
//============================================================================
//!@{

//! 叩き付けの攻撃判定が出ている間の踏み込みの速さ。約16進む
//! 攻撃の瞬間に体ごと前へ出て、距離を取るだけでは避けられない読み合いを作る。踏み込みが大きいと回避で下がっても間合いへ引き戻されるため、回避で外れる余地を残す距離にする
inline constexpr float ENEMY_LUNGE_SPEED = 80.0f;

//! 噛みつきの攻撃判定が出ている間の踏み込みの速さ。約7進む
inline constexpr float ENEMY_BITE_LUNGE_SPEED = 60.0f;

//! 薙ぎ払いの攻撃判定が出ている間の踏み込みの速さ。約18進む
inline constexpr float ENEMY_SWEEP_LUNGE_SPEED = 70.0f;

//!@}
//============================================================================
//! @name 当たり判定の左右の広さ (正面からの片側角度、ラジアン)
//============================================================================
//!@{

//! 叩き付けの広さ (約55度)。標準で、正面寄りだけに当たる
//! 攻撃ごとに広さを変え、予兆から読み取れる形と実際の危険範囲を一致させる。距離だけで判定すると、横へ回り込んで避ける判断が成り立たない
inline constexpr float ENEMY_HIT_HALF_ANGLE = 0.96f;

//! 噛みつきの広さ (約35度)。狭く、正面を外せば当たらない
inline constexpr float ENEMY_BITE_HIT_HALF_ANGLE = 0.61f;

//! 薙ぎ払いの広さ (約110度)。横へ回り込んでも当たるため、回避か距離で対処する
inline constexpr float ENEMY_SWEEP_HIT_HALF_ANGLE = 1.92f;

//!@}
//============================================================================
//! @name 敵の怯み
//============================================================================
//!@{

//! 弱攻撃1段で敵に溜まる怯み値。怯み値を溜めてしきい値を超えたら怯ませ、反撃できた手応えを敵の体の反応で伝える
//! 1発ごとに必ず怯むと敵が何もできない一方的な戦いになるため、溜める方式にする
//! 弱攻撃は手数が増えたため 14 から下げ、毎秒に溜まる量を前とほぼ同じにしている
inline constexpr int PLAYER_WEAK_POSTURE_DAMAGE = 12;

//! 強攻撃1段で敵に溜まる怯み値。怯ませるなら強攻撃、という役割にする
inline constexpr int PLAYER_HEAVY_POSTURE_DAMAGE = 45;

//! 敵の隙 (Recovery) へ入れた攻撃の怯み値の倍率。予兆を読んで踏み込んだことへの報酬
inline constexpr float PUNISH_POSTURE_MULTIPLIER = 2.0f;

//! 最初の怯みのしきい値。怯むたびに ENEMY_FLINCH_THRESHOLD_GROWTH 倍し、150 → 188 → 234 → 293 → 366 → 375 (上限) と上げる
inline constexpr float ENEMY_FLINCH_BASE_THRESHOLD = 150.0f;

//! 怯むたびにしきい値へ掛ける倍率。序盤は怯みやすく、終盤ほど狙って溜めないと怯まないようにし、1戦の怯みを数回に収める (体力2000 で8回前後だったため、1500 では6回前後の見込み)
inline constexpr float ENEMY_FLINCH_THRESHOLD_GROWTH = 1.25f;

//! 怯みのしきい値の上限
inline constexpr float ENEMY_FLINCH_THRESHOLD_MAX = 375.0f;

//! 攻撃が当たらない間に怯み値が減る速さ（毎秒）。散発的な攻撃でいつの間にか怯むのを防ぐ
inline constexpr float ENEMY_POSTURE_RECOVERY_PER_SECOND = 6.0f;

//! 怯んでいる時間（秒）。短すぎると気付けず、長すぎると反撃が一方的になる
inline constexpr float ENEMY_FLINCH_SECONDS = 0.90f;

//!@}
//============================================================================
//! @name 敵の怒り
//============================================================================
//!@{

//! 最初の怒りに必要な累計ダメージ。体力で決まる弱り具合が少しずつの変化なのに対し、怒りは殴り続けるとある瞬間に切り替わる変化にして、戦いの途中で立ち回りを変えさせる
inline constexpr float ENEMY_RAGE_DAMAGE_THRESHOLD = 260.0f;

//! 怒るたびに必要なダメージへ掛ける倍率。260 → 351 → 474 → 640 と増え、体力1500の1戦では3回怒る (累計 260、611、1085)
inline constexpr float ENEMY_RAGE_THRESHOLD_GROWTH = 1.35f;

//! 怒っている時間（秒）
inline constexpr float ENEMY_RAGE_SECONDS = 24.0f;

//! 怒りに入るときの咆哮の長さ（秒）。攻撃が来ない安全な時間で、プレイヤーが距離を取り直す間になる
inline constexpr float ENEMY_RAGE_ROAR_SECONDS = 1.30f;

//! 怒っている間の移動の速さの倍率。接近も周回も速くなる
//! 怒っている間に変えるのは攻撃の間隔と移動の速さだけで、予兆・判定・隙の長さは変えない。敵AIの側だけで縮めると戦闘判定の時間とずれ、振り下ろしより先に当たるため
inline constexpr float ENEMY_RAGE_MOVE_SCALE = 1.25f;

//! 怒っている間の様子見の長さの倍率。短いほど攻撃が続けて来る
inline constexpr float ENEMY_RAGE_CIRCLE_SCALE = 0.55f;

//! 怒っている間の怯みにくさの倍率。殴り返して止める対処が通りにくくなる
inline constexpr float ENEMY_RAGE_FLINCH_RESIST = 1.5f;

//!@}
//============================================================================
//! @name 敵の弱り具合 (体力ゲージの代わり)
//============================================================================
//!@{

//! 疲れの段階に入る体力の割合。疲れでは息が荒く頭が下がり、動きが少し鈍る
//! 敵の体力は数値やゲージで出さず、体の変化で弱ってきたことを伝える。段階が変わった瞬間は怯みと同じ動きでよろめかせ、変化に気付かせる
inline constexpr float ENEMY_TIRED_HP_RATIO = 0.50f;

//! 瀕死の段階に入る体力の割合。瀕死では足を引きずり、動きが遅く、攻撃後の隙が長い
inline constexpr float ENEMY_DYING_HP_RATIO = 0.20f;

//! 疲れの段階の移動の速さの倍率
inline constexpr float ENEMY_TIRED_MOVE_SCALE = 0.85f;

//! 瀕死の段階の移動の速さの倍率
inline constexpr float ENEMY_DYING_MOVE_SCALE = 0.55f;

//! 疲れの段階で隙 (Recovery) を伸ばす倍率。敵AIの隙だけを伸ばす。戦闘判定側の攻撃は先に終わって待機へ戻るため、次の攻撃の受け付けとは食い違わない
inline constexpr float ENEMY_TIRED_RECOVERY_SCALE = 1.20f;

//! 瀕死の段階で隙 (Recovery) を伸ばす倍率
inline constexpr float ENEMY_DYING_RECOVERY_SCALE = 1.50f;

//!@}
//============================================================================
//! @name プレイヤーの吹き飛ばし
//============================================================================
//!@{

//! 叩き付けを受けたときの吹き飛ばしの初速（単位/秒）。最も重く、約77飛ばされる
//! 受けた攻撃の重さを飛ばされる距離で伝える。速度は時間とともに二乗で落ちるため、飛ばされる距離は 初速 × 時間 / 3
inline constexpr float ENEMY_KNOCKBACK_SPEED = 420.0f;

//! 叩き付けを受けて飛ばされている時間（秒）
inline constexpr float ENEMY_KNOCKBACK_SECONDS = 0.55f;

//! 噛みつきを受けたときの吹き飛ばしの初速（単位/秒）。軽く押し戻されるだけで約11、すぐ動ける
inline constexpr float ENEMY_BITE_KNOCKBACK_SPEED = 150.0f;

//! 噛みつきを受けて飛ばされている時間（秒）
inline constexpr float ENEMY_BITE_KNOCKBACK_SECONDS = 0.22f;

//! 薙ぎ払いを受けたときの吹き飛ばしの初速（単位/秒）。横薙ぎで約51飛ばされる
inline constexpr float ENEMY_SWEEP_KNOCKBACK_SPEED = 340.0f;

//! 薙ぎ払いを受けて飛ばされている時間（秒）
inline constexpr float ENEMY_SWEEP_KNOCKBACK_SECONDS = 0.45f;

//!@}
//============================================================================
//! @name プレイヤーの回避 (前転)
//============================================================================
//!@{

//! 前転で進む距離。身長約18のプレイヤーで身長の2倍弱にあたり、モンスターハンターの前転 (約3m) に合わせた長さ
//! 移動は出だしが最も速く、止まり際へ向けて落ちる。等速だと滑って見えるため。距離と時間はプレイヤーの移動と前転のモーションの両方で参照する
inline constexpr float PLAYER_DODGE_DISTANCE = 34.0f;

//! 前転の移動の時間（秒）
//! 審査会で「回避が遅い」と指摘されたため 0.50 から縮めた。無敵の時間 (始めの16フレーム) は変えていない
inline constexpr float PLAYER_DODGE_SECONDS = 0.40f;

//! 前転のクリップを再生する長さ（秒）。移動 (PLAYER_DODGE_SECONDS) より少し長く、残りは移動しない起き上がり
//! 騎士の前転は元が約1.0秒の跳び込み前転なので、移動と同じ長さでは慌ただしく見える
//! 起き上がりの間に移動を押すと、そこで起き上がりを切り上げて歩き出せる (GameScene の入力の処理)
inline constexpr float PLAYER_DODGE_CLIP_SECONDS = 0.54f;

//! 前転を始めてから、続けて2回目の前転を始められるまでの時間（秒）。移動と攻撃はこの間も受け付ける
//! 起き上がり (PLAYER_DODGE_CLIP_SECONDS) が終わった直後にする。移動が終わった瞬間に次を出せると、起き上がらずに転がり続けて見える
//! 叩き付けの連続攻撃は2発の間が約0.7秒のため、これより長くすると2発目を前転で避けられなくなる
inline constexpr float PLAYER_DODGE_INTERVAL_SECONDS = 0.60f;

//! 続けて2回前転した後、2回目を始めてから3回目を始められるまでの時間（秒）
//! 始めの16フレーム (約0.27秒) は無敵のため、回数を区切らないと連打だけで敵の攻撃を避け続けられる。敵の連続攻撃は2発までなので、避けるための前転は2回で足りる
//! 前の前転を始めてからこの時間が過ぎていれば、続けた前転として数えない
inline constexpr float PLAYER_DODGE_CHAIN_INTERVAL_SECONDS = 1.20f;

//!@}

}    // namespace Tuning

//--------------------------------------------------------------
//! 攻撃の途中、クリップの決まった瞬間に起こすタイムラインのイベントの種類
//! @detail 命中したときの演出とは別で、当たらなくても起きます (振りの風切り音、地面を叩いた火花など)。
//--------------------------------------------------------------
enum class TimelineEventType
{
    Sound,       //!< 効果音
    CameraShake, //!< カメラの揺れ
    Sparks,      //!< 剣先から出る火花
    Count        //!< 種類の数
};

//--------------------------------------------------------------
//! イベントで鳴らせる効果音。SoundManager に登録された音に対応する
//--------------------------------------------------------------
enum class TimelineSound
{
    Whoosh,       //!< 風切り音。回避と同じ音
    SwordHit,     //!< 斬撃音。命中時と同じ音
    DragonAttack, //!< 竜の攻撃の音
    Roar,         //!< 咆哮
    Count         //!< 種類の数
};

//--------------------------------------------------------------
//! 攻撃の途中で起こす1つのイベント
//! @detail 時刻をクリップの秒で持つため、再生速度を変えても振りの同じ瞬間に起きます。
//--------------------------------------------------------------
struct TimelineEvent
{
    float time = 0.0f;            //!< 起こす時刻（クリップの秒）

    //! イベントの種類
    TimelineEventType type = TimelineEventType::Sound;

    //! Sound で鳴らす効果音
    TimelineSound sound = TimelineSound::Whoosh;

    float strength = 1.0f;        //!< 揺れの強さ、または火花の大きさ
    float duration = 0.2f;        //!< CameraShake で揺れる時間（秒）
    int count = 12;               //!< Sparks で出す火花の本数
};

//--------------------------------------------------------------
//! プレイヤーのコンボ1段分の、クリップの区間と時間の対応
//! @detail 段ごとにクリップのどこから再生し、どこで振り、どこで終わるかを持ち、戦闘判定の時間はそこから計算します。
//!         見た目の振りと判定がずれないようにするためです。
//!         振っている区間は、クリップの右腕の回転の速さが最大の50%を超える区間を測り、前後へ少し余裕を持たせた値です。
//!         構成はモンスターハンターの片手剣を参考にしています。
//!           弱: 低く踏み込む振り下ろし → 斬り上げ → 反対側からの横薙ぎ (走りからはダッシュ攻撃)
//!           強: 振りかぶって踏み込む振り下ろし → 前進しながらの回転斬り → 沈み込んで振り抜く回転斬り
//!         出が早く、振り終わりからすぐ次へつながるように、振りの手前から再生を始めて溜めを短くし、振り終わった直後から次の段へつなげます。
//!         値は assets/data/attack_timeline.txt で上書きでき、ゲーム内のタイムラインエディター (F6) で編集して保存します。
//--------------------------------------------------------------
struct PlayerComboStep
{
    //--------------------------------------------------------------
    //! @name クリップの区間と再生速度
    //--------------------------------------------------------------
    //!@{

    std::string clipFile;        //!< 使うクリップの .fbx のパス
    float clipStart = 0.0f;      //!< 再生を始める位置（クリップの秒）。溜めの前半を飛ばす
    float hitStart = 0.0f;       //!< 攻撃判定が出始める位置（クリップの秒）
    float hitEnd = 0.0f;         //!< 攻撃判定が消える位置（クリップの秒）

    //! 次の入力が無いときに攻撃が終わる位置（クリップの秒）
    float clipEnd = 0.0f;

    float playbackRate = 1.0f;   //!< 再生速度。1 はクリップ本来の速さ

    //! 判定が消えてから、予約した次の段へ移れるまでの時間（ゲーム内の秒）
    float comboLinkSeconds = 0.0f;

    //!@}
    //--------------------------------------------------------------
    //! @name 動きと演出の調整
    //--------------------------------------------------------------
    //!@{

    //! 踏み込み (ルートモーション) の倍率。1 はクリップどおり。クリップの移動量では足りない技だけ上げる
    //! 地面を蹴らずに滑って見えるため、跳んでいる間の移動が主な技 (ダッシュ攻撃) 以外では 1 のままにする
    float rootMotionScale = 1.0f;

    //! 剣の軌跡を出す区間の始まり（クリップの秒）。負の値なら攻撃判定と同じ区間
    float trailStart = -1.0f;

    //! 剣の軌跡を出す区間の終わり（クリップの秒）。負の値なら攻撃判定と同じ区間
    float trailEnd = -1.0f;

    //! 途中で起こすイベント (効果音、カメラの揺れ、火花)
    std::vector<TimelineEvent> events;

    //! 剣を持たない左腕に使うクリップの動きの割合。1 はクリップどおり、0 は待機の構えのまま
    //! 振るたびに左腕を体の横へ大きく投げ出すクリップでは、小さくして待機の構えの腕へ近づけ、振りの勢いだけを少し残す
    float offHandClipAmount = 1.0f;

    //! 剣を持つ右腕の付け根 (肩と上腕) に使うクリップの動きの割合。1 はクリップどおり
    //! 前腕と手はクリップのままなので、剣の振りを残して腕の開きだけを小さくできる
    float swordArmClipAmount = 1.0f;

    //! 跳ぶ技か。true の技の間は、接地の計算で体を地面へ引き下ろさず、跳んだ高さを残す
    bool leavesGround = false;

    //! 跳ぶ技が着地する時刻（クリップの秒）。これより後は跳ぶ技として扱わず、足を地面に合わせる。負の値なら技の終わりまで跳ぶ技として扱う
    //! @detail 着地した後のしゃがみや硬直でも体を下ろさないと、クリップで足が体へ引き寄せられた分だけ浮いて見えます。
    float landSeconds = -1.0f;

    //! 腰の高さの基準にするクリップの時刻（クリップの秒）。この時刻の腰の高さを立ち姿の高さとみなす
    //! 負の値なら、技を始めた瞬間の腰の高さを直前の姿勢の高さへそろえ、技の間はそのまま保つ
    //! @detail 時刻を指定した場合は、技の間にクリップ本来の腰の上下動をそのまま出します。直前の姿勢とのつなぎ目の差は、短い時間で 0 へ戻します。
    //!         負の値のやり方では、しゃがんで終わる技から跳ぶ技へつないだときに、しゃがんだ高さに合わせて跳ぶ技の全体が下がり、跳んだ高さが消えます。
    float hipsReferenceSeconds = -1.0f;

    //! 地面に着いている足を基準に体を動かすか。true の技の間は、低い方の足 (つま先) が地面の上で止まって見えるように、キャラクターの位置をずらす
    //! @detail 位置のずらしは GameScene::UpdatePlantedFootAnchor が行います。腰の移動を踏み込みとして足すやり方 (rootMotionScale) と違い、クリップ自体が足を引きずっている所でも滑りません。
    //!         使う技では、二重に進まないよう rootMotionScale を 0 にします。
    bool anchorPlantedFoot = false;

    //!@}
    //--------------------------------------------------------------
    //! @name 区間の長さと位置の計算
    //--------------------------------------------------------------
    //!@{

    //  予兆の長さ（ゲーム内の秒）を求める
    float WindupSeconds() const { return (hitStart - clipStart) / playbackRate; }

    //  攻撃判定が出ている長さ（ゲーム内の秒）を求める
    float ActiveSeconds() const { return (hitEnd - hitStart) / playbackRate; }

    //  攻撃判定が消えてから攻撃が終わるまでの長さ（ゲーム内の秒）を求める
    float RecoverySeconds() const { return (clipEnd - hitEnd) / playbackRate; }

    //  攻撃全体の長さ（ゲーム内の秒）を求める
    float TotalSeconds() const { return (clipEnd - clipStart) / playbackRate; }

    //  剣の軌跡を出す区間の始まり（クリップの秒）を求める。trailStart が負なら hitStart
    float TrailStart() const { return trailStart >= 0.0f ? trailStart : hitStart; }

    //  剣の軌跡を出す区間の終わり（クリップの秒）を求める。trailEnd が負なら hitEnd
    float TrailEnd() const { return trailEnd >= 0.0f ? trailEnd : hitEnd; }

    //  予約した次の段へ移れるようになる位置（クリップの秒）を求める
    float ComboLinkClipTime() const { return hitEnd + comboLinkSeconds * playbackRate; }

    //!@}
};

//--------------------------------------------------------------
//! 編集できるプレイヤーの技。並び順はタイムラインエディターの表示とファイルの書き出しの順
//--------------------------------------------------------------
enum class PlayerAttackSlot
{
    Weak1, Weak2, Weak3,
    Heavy1, Heavy2, Heavy3,
    Dash,
    Count
};

//! 技の数。技ごとの配列の要素数に使う
inline constexpr int PLAYER_ATTACK_SLOT_COUNT = static_cast<int>(PlayerAttackSlot::Count);

//  技をファイルへ書くときの英数字の名前を取得する
//! @param  [in] slot 名前を取得する技
//! @return assets/data/attack_timeline.txt で技を識別する名前
inline const char* PlayerAttackSlotKey(PlayerAttackSlot slot)
{
    static const char* keys[PLAYER_ATTACK_SLOT_COUNT] = {
        "weak1", "weak2", "weak3", "heavy1", "heavy2", "heavy3", "dash" };
    return keys[static_cast<int>(slot)];
}

//  技を画面に出すときの名前を取得する
//! @param  [in] slot 名前を取得する技
//! @return タイムラインエディターに表示する日本語の名前
inline const char* PlayerAttackSlotLabel(PlayerAttackSlot slot)
{
    static const char* labels[PLAYER_ATTACK_SLOT_COUNT] = {
        "弱1", "弱2", "弱3", "強1", "強2", "強3", "ダッシュ" };
    return labels[static_cast<int>(slot)];
}

//  攻撃の種類とコンボの段から技を求める
//! @param  [in] heavy     true なら強攻撃、false なら弱攻撃
//! @param  [in] comboStep コンボの段。1〜3 の範囲へ収めてから使う
//! @param  [in] dash      true なら段に関係なくダッシュ攻撃
//! @return 対応する技
inline PlayerAttackSlot PlayerAttackSlotOf(bool heavy, int comboStep, bool dash = false)
{
    if (dash)
        return PlayerAttackSlot::Dash;
    const int index = std::clamp(comboStep, 1, 3) - 1;
    return static_cast<PlayerAttackSlot>((heavy ? 3 : 0) + index);
}

//--------------------------------------------------------------
//! 技の既定値の組。プレイヤーのモデルごとにクリップの骨格が違うため、組を分ける
//! @detail 使う組はモデルの設定 (CharacterModelProfile::attackSet) で決まり、ActivePlayerAttackSet へ設定します。
//--------------------------------------------------------------
enum class PlayerAttackSet : unsigned char
{
    SwordShield,  //!< Mixamo の Sword and Shield Pack のクリップ
    Knight,       //!< 騎士のモデル (assets/model/Knight) のクリップ
};

//  使用中の技の既定値の組を取得する
//! @return 書き換えられる参照。初期値は PlayerAttackSet::SwordShield
inline PlayerAttackSet& ActivePlayerAttackSet()
{
    static PlayerAttackSet active = PlayerAttackSet::SwordShield;
    return active;
}

//  騎士の技の既定値を取得する
//! @param  [in] slot 既定値を取得する技
//! @return 技の既定値
//! @detail 弱1は KinemIQ の Sword - slash (Universal Animation Library) を、tools/blender_export_knight.py で騎士の骨格へ移したクリップ (ual_slash) の脚を作り直したものです (slash_step)。
//!         弱2・弱3は騎士の元のクリップ combo_attack の2回目と3回目の脚を作り直したものです (combo_step・combo_finish)。
//!         3つとも上半身は元のクリップのままで、待機→弱1→弱2→弱3→待機の構えの移り変わりで足が床を滑らないよう、片足を着いたまま踏みかえる脚にしています。
//!         振っている区間は、剣先の速さが最大の50%を超える区間を Blender で測り、前後へ少し余裕を持たせた値です。
//!         計測値は combo_attack の2回目 1.12-1.32、3回目 2.04-2.16 (クリップは25fps、単位はクリップの秒) です。
//!         combo_attack は最後には元の位置へ戻る作りで、3回目は右足を踏み出して戻します (combo_finish は戻りを2倍速にして、待機の構えで終えます)。
//!         そのため弱3は踏み込みの倍率を 0 にし、地面に着いた足を基準に体を動かします (anchorPlantedFoot)。
//!         強攻撃とダッシュ攻撃は、Sword and Shield Pack の技を騎士の骨格へ移し替えたクリップ (名前の頭に mx_) です。
//!         騎士の元の攻撃は3本だけで、どれもその場で振るため、踏み込みや回転、跳んで前へ出る動きを作れないためです。
//!         移し替えても秒数は変わらないので、時間と踏み込みの倍率は Sword and Shield Pack と同じ値です。
inline const PlayerComboStep& DefaultKnightAttack(PlayerAttackSlot slot)
{
    static const char* const combo = "assets/model/Knight/anim/Knight_combo_attack.fbx";
    static const PlayerComboStep* const defaults = []
    {
    static PlayerComboStep steps[PLAYER_ATTACK_SLOT_COUNT] = {
        // 弱攻撃と強攻撃の役割を分けるため、弱攻撃は出 (押してから判定が出るまで) を約0.2秒以下、強攻撃は約0.45〜0.5秒にしている
        // 弱攻撃の再生の速さは、1.35〜1.4倍速では「少し速い」と言われたため、1.1〜1.2倍速にしている
        // 以前は弱1の出が0.24秒、強2の出が0.22秒で、強攻撃の方が威力も手数も上だったため、弱攻撃を使う理由が無かった
        // 弱1: slash_step。剣を右肩の上へ上げ、右足を大きく踏み込みながら右上から左下へ斜めに斬る (上半身は ual_slash のまま)
        // 待機の構え (左足が前) で始まり、左足を着いたまま右足を左足の前へ踏み込む。元の ual_slash は両足をそろえた構えで始まり、待機からつなぐと左足が床を約1m滑った
        // 振り上げきる 0.33 秒の手前 (0.16 秒) から1.1倍速で再生し、出を0.16秒にする。振っている区間はクリップの 0.34-0.50 秒
        // 右足は技の始め (0.16 秒) から浮かせ、振り終わり近く (0.50 秒) で着地する。短い時間で大きく踏み込むと、足の速さが人に見えなかった
        // 右足は左足の右前へ着地させ、腰は両足の間まで運ぶ。腰を約3.3しか前へ出さず深く沈めると、踏み込まずにその場でしゃがんだように見えた
        // 振り抜いた後 (0.62-1.04 秒) は、左足を着いたまま右足を引いて待機の構えへ戻る (体も踏み込む前の位置へ戻る)。弱2へつなぐときは戻る前に次の段が始まる
        // 踏み込みの倍率を 1 にし、腰の移動をそのまま前進にする (振り終わりまでに約6.7前へ出る。身長は約18)
        // 以前の弱1 (combo_attack の1回目) は審査会で「見た目がダサい」「少し後ろへ引くので当たらない」と指摘された
        // 騎士の attack_downward・attack_horizontal、Sword and Shield Pack の attack (2)・attack (4)・slash (2)・slash (3)・slash (5) も試したが、
        // 弱3と似ている、腕が棒のように見える、振りが見えない、ずっとしゃがんでいる、などの理由で採らなかった
        { "assets/model/Knight/anim/Knight_slash_step.fbx", 0.16f, 0.34f, 0.52f, 1.04f, 1.10f, 0.04f, 1.0f },
        // 弱2: combo_step。上半身は combo_attack の2回目 (1.00-1.70 秒) のまま、脚だけを作り直したクリップ (単位はクリップの秒で、0 が combo_attack の 1.00 秒)
        // 両足は弱1で踏み込んだ位置に着いたまま、腰のひねりで斬り返し、前の右足へ体重を移す (踏み込みの倍率は 1 で、約0.8前へ出る)。左足は弱1の始めから弱3の振り終わりまで同じ場所に着いたまま
        // 左足を前へ踏みかえていたときは、足の開きが狭く腰の低い構えから左足だけを持ち上げるので、不自然に見えた
        // 弱3へつながないときは、振った後 (0.62-1.10 秒) に、弱1と同じく左足を着いたまま右足を引いて待機の構えへ戻る
        { "assets/model/Knight/anim/Knight_combo_step.fbx", 0.00f, 0.06f, 0.38f, 1.10f, 1.20f, 0.04f, 1.0f },
        // 弱3: combo_finish。上半身は combo_attack の3回目 (1.70 秒から。0 が combo_attack の 1.70 秒) のまま。締めなので硬直を長めに残す。振りの手前の構えを飛ばし、出を0.21秒にする
        // combo_attack は振り抜いた後に右足を前へ出したまま体をひねっていて、そこから待機へ移ると両足が床を約0.9m滑った
        // combo_finish は振り抜いた後、左足を着いたまま右足を引いて待機の構えへ戻る。戻りは combo_attack の2倍速 (3倍速では右足が人の速さに見えなかった)
        // combo_attack の3回目は左足が前の構えから始まるが、combo_finish は弱2の構え (右足が前) のまま、右足だけを約0.7m踏み出す
        { "assets/model/Knight/anim/Knight_combo_finish.fbx", 0.00f, 0.24f, 0.54f, 1.20f, 1.15f, 0.08f, 0.0f },
        // 強1: slash を移したもの。クリップの始めから等速で再生し、高く振りかぶる0.5秒を見せてから踏み込んで振り下ろす
        { "assets/model/Knight/anim/Knight_mx_slash.fbx", 0.00f, 0.50f, 0.72f, 1.30f, 1.00f, 0.10f },
        // 強2: attack (3) を移したもの。前進しながら回転して2回斬る。構えから再生し、出を0.47秒にする
        { "assets/model/Knight/anim/Knight_mx_attack_3.fbx", 0.10f, 0.62f, 1.05f, 1.60f, 1.10f, 0.12f },
        // 強3: slash (4) を移したもの。沈み込んで振り抜く回転斬り。締めの大技なので硬直が最も長い。出は0.47秒
        { "assets/model/Knight/anim/Knight_mx_slash_4.fbx", 0.70f, 1.22f, 1.50f, 2.30f, 1.10f, 0.10f },
        // ダッシュ攻撃: attack を移したもの。跳び上がって前へ出る斬り下ろし。踏み込みは Sword and Shield Pack と同じ1.6倍
        { "assets/model/Knight/anim/Knight_mx_attack.fbx", 0.55f, 0.98f, 1.34f, 2.05f, 1.45f, 0.06f, 1.6f },
    };
    // 弱攻撃は振るたびに左腕を体の横へ投げ出すため、左腕は待機の構えへ近づける (弱1はクリップの動きを3割だけ残し、振りに合わせて少し揺れる程度にする)
    // 弱2・弱3は3割では左腕が体の横に貼り付いて見え、クリップどおりでは真横へまっすぐ伸びて大げさに見えたため、振りと反対へ開く動きが見える65%にする
    // 剣を持つ右腕はクリップのまま動かす (弱1は肩から大きく振るので、構えへ寄せると振りが小さく見える)
    for (int i = 0; i < 3; ++i)
        steps[i].offHandClipAmount = i == 0 ? 0.3f : 0.65f;
    // combo_attack は腰ごと体の向きを変えながら足を踏みかえる (弱3では左足を軸に約95度回り、右足を約1.4m前へ踏み出す)
    // 腰の前後左右の動きを消して再生すると、地面に着いた足が大きく滑るため、着いている足を基準に体を動かす
    // 踏み込みの倍率は 0 のままにする (腰の移動は足の動きに含まれる)
    // 弱1と弱2は、腰の移動がそのまま足の動きに合うように作ったクリップなので、踏み込みの倍率 1 で動かす
    steps[2].anchorPlantedFoot = true;
    // 弱1〜弱3のクリップは購入した素材から作ったものなので、リポジトリに入らない。騎士のモデルだけが置いてある環境で読もうとすると、
    // Debug ビルドがクリップの読み込みの assert で止まった。1つでも無ければ、作り直す前の弱攻撃 (combo_attack の3回の振り) を3段とも使う
    // 段ごとに混ぜると、前の段の終わりと次の段の始まりの構えが合わないため、3段まとめて切り替える
    bool weakClipsAvailable = true;
    for (int i = 0; i < 3; ++i)
    {
        std::error_code error;
        weakClipsAvailable = weakClipsAvailable && std::filesystem::exists(steps[i].clipFile, error);
    }
    if (!weakClipsAvailable)
    {
        std::cout << "[Player] weak attack clips (Knight_slash_step / combo_step / combo_finish) not found, using Knight_combo_attack" << std::endl;
        steps[0] = { combo, 0.20f, 0.48f, 0.84f, 1.00f, 1.15f, 0.06f, 0.0f };
        steps[1] = { combo, 1.00f, 1.06f, 1.38f, 1.60f, 1.15f, 0.06f, 0.0f };
        steps[2] = { combo, 1.60f, 1.94f, 2.24f, 2.70f, 1.10f, 0.10f, 0.0f };
        for (int i = 0; i < 3; ++i)
        {
            steps[i].offHandClipAmount = 0.3f;
            steps[i].anchorPlantedFoot = true;
        }
        // combo_attack の1回目は右腕を体の真横へ伸ばして振るため、肩と上腕を待機の構えへ半分近づける
        steps[0].swordArmClipAmount = 0.5f;
    }
    // 強攻撃は盾を持つ動きを移したもので、振りかぶりや回転のたびに盾の腕でバランスを取るように左腕を真横へ広げる
    // 盾を持たない騎士では腕を振り回して見えるので、弱攻撃と同じく構えへ寄せる (回転の勢いが出るよう、弱攻撃より少し多めに残す)
    for (int i = 3; i < 6; ++i)
        steps[i].offHandClipAmount = 0.4f;
    // 強3 (slash (4) を移したもの) は始めの 0.84 秒の時点ですでに跳び上がっていて、腰が立ち姿より高い
    // 腰の高さはクリップの先頭 (立ち姿) を基準にし、跳ぶ技として扱う
    steps[5].leavesGround = true;
    steps[5].hipsReferenceSeconds = 0.0f;
    // 振り抜いた後 (判定の終わりの1.50秒) には着地して沈み込んでいる。以後も体を下ろさないと、しゃがんだ硬直の間ずっと浮いて見えた
    steps[5].landSeconds = 1.50f;
    return steps;
    }();
    return defaults[static_cast<int>(slot)];
}

//  技の既定値を取得する。値のファイルが無いときと、タイムラインエディターで既定に戻すときに使う
//! @param  [in] slot 既定値を取得する技
//! @return ActivePlayerAttackSet の組の、技の既定値
inline const PlayerComboStep& DefaultPlayerAttack(PlayerAttackSlot slot)
{
    if (ActivePlayerAttackSet() == PlayerAttackSet::Knight)
        return DefaultKnightAttack(slot);
    // 右腕の振りの計測値 (クリップの秒): slash(5) 0.49-0.64 / slash 0.55-0.64 / slash(3) 0.74-0.86 /
    // attack 1.05-1.28 / attack(4) 0.17-0.55 / attack(3) 0.68-0.81 / slash(4) 1.28-1.40
    static const PlayerComboStep defaults[PLAYER_ATTACK_SLOT_COUNT] = {
        // 弱1: slash (5)。低く踏み込んで斬り、戻る。出が早い基本の一撃
        // 立ち止まった状態からいきなり跳ぶのは弱攻撃の出だしに合わないため、跳躍斬りの attack はダッシュ攻撃に使う
        // 騎士の組と同じく、弱攻撃は出を速く、強攻撃は振りかぶりを長く見せて役割を分ける
        { "assets/motion/sword and shield slash (5).fbx", 0.30f, 0.44f, 0.70f, 1.20f, 1.45f, 0.04f },
        // 弱2: slash (3)。低い位置から斬り上げる
        // 1段目と見分けられるよう、右手の軌跡を測って1段目と軌道が逆向きのクリップを選んでいる
        { "assets/motion/sword and shield slash (3).fbx", 0.50f, 0.68f, 0.92f, 1.60f, 1.45f, 0.05f },
        // 弱3: attack (4)。反対側から横へ薙ぐ。振り下ろし → 斬り上げ → 横薙ぎと、段ごとに剣の向きを変える
        { "assets/motion/sword and shield attack (4).fbx", 0.02f, 0.15f, 0.58f, 0.95f, 1.35f, 0.08f },
        // 強1: slash。高く振りかぶり、約42cm踏み込みながら振り下ろす
        // クリップの始めから等速で再生し、溜めを0.5秒見せて、弱攻撃より重い一撃にする
        { "assets/motion/sword and shield slash.fbx",      0.00f, 0.50f, 0.72f, 1.30f, 1.00f, 0.10f },
        // 強2: attack (3)。約226cm前進しながら回転して斬る
        // 回転しながら2回振るクリップで、2回目の振りは0.75〜1.05秒 (手の速さが最大なのは0.95秒)
        // 判定の終わりを2回目の振りの終わりに合わせ、振り切る前に次の段が始まらないようにする
        // 振りの区間は右腕の関節の回転だけでなく、体の回転で剣が動く分も含めて測っている
        { "assets/motion/sword and shield attack (3).fbx", 0.10f, 0.62f, 1.05f, 1.60f, 1.10f, 0.12f },
        // 強3: slash (4)。沈み込んで振り抜く回転斬り。締めの大技なので硬直が最も長い
        { "assets/motion/sword and shield slash (4).fbx",  0.70f, 1.22f, 1.50f, 2.30f, 1.10f, 0.10f },
        // ダッシュ攻撃: attack (跳び上がって約223cm前へ出る斬り下ろし)
        // 踏み込みはクリップのままだと約22 (身長の1.2倍) で、走りから出す技としては短い。跳んでいる間の移動なので、
        // 1.6倍 (約36、身長の2倍) まで伸ばしても地面を滑って見えない
        { "assets/motion/sword and shield attack.fbx", 0.55f, 0.98f, 1.34f, 2.05f, 1.45f, 0.06f, 1.6f },
    };
    return defaults[static_cast<int>(slot)];
}

//  ゲームで使う技のデータを、書き換えられる参照で取得する
//! @param  [in] slot 取得する技
//! @return 技のデータ。タイムラインエディターで書き換えた値は、その場でゲームの攻撃にも反映される
//! @detail 起動時は既定値で始まり、assets/data/attack_timeline.txt があればその値で上書きされます。
inline PlayerComboStep& EditablePlayerAttack(PlayerAttackSlot slot)
{
    static std::array<PlayerComboStep, PLAYER_ATTACK_SLOT_COUNT> steps = [] {
        std::array<PlayerComboStep, PLAYER_ATTACK_SLOT_COUNT> result;
        for (int i = 0; i < PLAYER_ATTACK_SLOT_COUNT; ++i)
            result[i] = DefaultPlayerAttack(static_cast<PlayerAttackSlot>(i));
        return result;
    }();
    return steps[static_cast<int>(slot)];
}

//  コンボの段の技のデータを取得する
//! @param  [in] heavy     true なら強攻撃、false なら弱攻撃
//! @param  [in] comboStep コンボの段 (1〜3)
//! @return 技のデータ
inline const PlayerComboStep& PlayerComboStepOf(bool heavy, int comboStep)
{
    return EditablePlayerAttack(PlayerAttackSlotOf(heavy, comboStep));
}

//  走っているときに弱攻撃を押すと出るダッシュ攻撃のデータを取得する
//! @return ダッシュ攻撃のデータ
//! @detail 走りから派生して大きく踏み込み、距離を詰めて斬ります。モンスターハンターの片手剣の突進斬りと同じ役割です。
//!         立ち止まった状態の弱攻撃1段目の代わりに出て、そのまま弱攻撃の2段目へつなげられます。
inline const PlayerComboStep& PlayerDashAttackStep()
{
    return EditablePlayerAttack(PlayerAttackSlot::Dash);
}

//  プレイヤーの弱攻撃1段分の威力のデータを取得する
//! @return 弱攻撃のダメージと怯み値。時間は PlayerComboStepOf で取得する
inline const AttackData& PlayerWeakAttack()
{
    static const AttackData data = [] {
        AttackData attack;
        attack.attackId = "player_weak";                              // プレイヤーの弱攻撃を識別する名前
        attack.animationName = "sword_shield_slash";                  // 弱攻撃のアニメーションの名前
        attack.damage = Tuning::PLAYER_WEAK_DAMAGE;
        attack.postureDamage = Tuning::PLAYER_WEAK_POSTURE_DAMAGE;
        return attack;
    }();
    return data;
}

//  プレイヤーの強攻撃1段分の威力のデータを取得する
//! @return 強攻撃のダメージと怯み値。時間は PlayerComboStepOf で取得する
inline const AttackData& PlayerHeavyAttack()
{
    static const AttackData data = [] {
        AttackData attack;
        attack.attackId = "player_heavy";                             // プレイヤーの強攻撃を識別する名前
        attack.animationName = "sword_shield_attack";                 // 強攻撃のアニメーションの名前
        attack.damage = Tuning::PLAYER_HEAVY_DAMAGE;
        attack.postureDamage = Tuning::PLAYER_HEAVY_POSTURE_DAMAGE;
        return attack;
    }();
    return data;
}

//--------------------------------------------------------------
//! 敵の攻撃の種類
//! @detail 攻撃が1種類だけだと、待てば必ず同じことが起きるため読み合いになりません。
//!         予兆の長さ・射程・隙の大きさを変えた種類を用意し、プレイヤーが予兆を見て回避する、踏み込む、距離を取るを選べるようにします。
//--------------------------------------------------------------
enum class EnemyAttackKind
{
    Slam,     //!< 標準。予兆が長く、隙も大きい
    Bite,     //!< 速い。予兆が短く隙も小さいが、射程が短い
    Sweep,    //!< 遅い。予兆が非常に長いが、射程が広く隙が最大

    //! 体ごと半回転して尾で薙ぐ。危ないのは正面ではなく側面と背後
    //! ほかの3種類とは危険な方向が逆なので、どこに立つかも読み合いになる
    TailSpin,

    Fireball, //!< 離れた相手への攻撃。吐いた瞬間にプレイヤーがいた場所へ火球が飛ぶ
    Charge,   //!< 離れた相手への攻撃。向きを決めて一直線に走り、相手を通り過ぎて止まる
};

//  叩き付けの攻撃データを取得する
//! @return 叩き付けの時間、届く距離、ダメージ
inline const AttackData& EnemyBasicAttack()
{
    static const AttackData data = [] {
        AttackData attack;
        attack.attackId = "enemy_slam";                               // 叩き付けを識別する名前
        attack.animationName = "attack";                              // 敵の攻撃クリップ
        attack.frames.anticipationSeconds = Tuning::ENEMY_ANTICIPATION;
        attack.frames.activeSeconds = Tuning::ENEMY_ACTIVE;
        attack.frames.recoverySeconds = Tuning::ENEMY_RECOVERY;
        attack.frames.cooldownSeconds = Tuning::ENEMY_COOLDOWN;
        attack.broadPhaseFilter.maxDistance = Tuning::ENEMY_HIT_RANGE;
        attack.damage = Tuning::ENEMY_DAMAGE;
        attack.sfx = "dragon_attack";                                 // 竜の攻撃の効果音
        return attack;
    }();
    return data;
}

//  噛みつきの攻撃データを取得する。速いが射程が短く、隙も小さい
//! @return 噛みつきの時間、届く距離、ダメージ
inline const AttackData& EnemyBiteAttack()
{
    static const AttackData data = [] {
        AttackData attack;
        attack.attackId = "enemy_bite";                               // 噛みつきを識別する名前
        attack.animationName = "attack";                              // 敵の攻撃クリップ。再生速度と区間を変えて使う
        attack.frames.anticipationSeconds = Tuning::ENEMY_BITE_ANTICIPATION;
        attack.frames.activeSeconds = Tuning::ENEMY_BITE_ACTIVE;
        attack.frames.recoverySeconds = Tuning::ENEMY_BITE_RECOVERY;
        attack.frames.cooldownSeconds = Tuning::ENEMY_BITE_COOLDOWN;
        attack.broadPhaseFilter.maxDistance = Tuning::ENEMY_BITE_HIT_RANGE;
        attack.damage = Tuning::ENEMY_BITE_DAMAGE;
        attack.sfx = "dragon_attack";                                 // 竜の攻撃の効果音
        return attack;
    }();
    return data;
}

//  薙ぎ払いの攻撃データを取得する。予兆が長く射程が広く、隙も最大
//! @return 薙ぎ払いの時間、届く距離、ダメージ
inline const AttackData& EnemySweepAttack()
{
    static const AttackData data = [] {
        AttackData attack;
        attack.attackId = "enemy_sweep";                              // 薙ぎ払いを識別する名前
        attack.animationName = "attack";                              // 敵の攻撃クリップ。再生速度と区間を変えて使う
        attack.frames.anticipationSeconds = Tuning::ENEMY_SWEEP_ANTICIPATION;
        attack.frames.activeSeconds = Tuning::ENEMY_SWEEP_ACTIVE;
        attack.frames.recoverySeconds = Tuning::ENEMY_SWEEP_RECOVERY;
        attack.frames.cooldownSeconds = Tuning::ENEMY_SWEEP_COOLDOWN;
        attack.broadPhaseFilter.maxDistance = Tuning::ENEMY_SWEEP_HIT_RANGE;
        attack.damage = Tuning::ENEMY_SWEEP_DAMAGE;
        attack.sfx = "dragon_attack";                                 // 竜の攻撃の効果音
        return attack;
    }();
    return data;
}

//  尾回転の攻撃データを取得する。体ごと半回転して尾で薙ぐ
//! @return 尾回転の時間、届く距離、ダメージ
//! @detail 危ないのは正面ではなく側面と背後です。ほかの3種類を避けて横へ回り込むだけで安全にならないよう、その位置へ当てる役割を持ちます。
//!         当たり判定の基準の向きは正面ではなく尾の向きで、EnemyAttackUsesTailArc で判別します。
inline const AttackData& EnemyTailSpinAttack()
{
    static const AttackData data = [] {
        AttackData attack;
        attack.attackId = "enemy_tail_spin";                          // 尾回転を識別する名前
        attack.animationName = "walk"; // 専用モーションが無いモデルでは、回転中は歩きのクリップで脚を動かす
        attack.frames.anticipationSeconds = Tuning::ENEMY_SPIN_ANTICIPATION;
        attack.frames.activeSeconds = Tuning::ENEMY_SPIN_ACTIVE;
        attack.frames.recoverySeconds = Tuning::ENEMY_SPIN_RECOVERY;
        attack.frames.cooldownSeconds = Tuning::ENEMY_SPIN_COOLDOWN;
        attack.broadPhaseFilter.maxDistance = Tuning::ENEMY_SPIN_HIT_RANGE;
        attack.damage = Tuning::ENEMY_SPIN_DAMAGE;
        attack.sfx = "dragon_attack";                                 // 竜の攻撃の効果音
        return attack;
    }();
    return data;
}

//  火球の攻撃データを取得する
//! @return 火球の時間とダメージ。当たり判定は敵の体ではなく、飛んでいく火球にある
//! @detail この攻撃の判定時間には敵の体で何も当てません (EnemyMaxHitsOf が 0)。
//!         火球は吐いた後も飛び続け、敵の攻撃の段階とは別に当たるため、ダメージは火球が着弾したときに与えます。
inline const AttackData& EnemyFireballAttack()
{
    static const AttackData data = [] {
        AttackData attack;
        attack.attackId = "enemy_fireball";                           // 火球を識別する名前
        attack.animationName = "idle"; // 専用モーションが無いため、立ち姿勢に首とあごの構えを重ねる
        attack.frames.anticipationSeconds = Tuning::ENEMY_FIREBALL_ANTICIPATION;
        attack.frames.activeSeconds = Tuning::ENEMY_FIREBALL_ACTIVE;
        attack.frames.recoverySeconds = Tuning::ENEMY_FIREBALL_RECOVERY;
        attack.frames.cooldownSeconds = Tuning::ENEMY_FIREBALL_COOLDOWN;
        attack.broadPhaseFilter.maxDistance = 0.0f;                   // 敵の体では当てないため 0
        attack.damage = Tuning::ENEMY_FIREBALL_DAMAGE;
        attack.sfx = "dragon_attack";                                 // 竜の攻撃の効果音
        return attack;
    }();
    return data;
}

//  突進の攻撃データを取得する。向きを決めて一直線に走り、体でぶつかる
//! @return 突進の時間、届く距離、ダメージ
inline const AttackData& EnemyChargeAttack()
{
    static const AttackData data = [] {
        AttackData attack;
        attack.attackId = "enemy_charge";                             // 突進を識別する名前
        attack.animationName = "walk"; // 専用モーションが無いため、走っている間は歩きのクリップを速く再生する
        attack.frames.anticipationSeconds = Tuning::ENEMY_CHARGE_ANTICIPATION;
        attack.frames.activeSeconds = Tuning::ENEMY_CHARGE_ACTIVE;
        attack.frames.recoverySeconds = Tuning::ENEMY_CHARGE_RECOVERY;
        attack.frames.cooldownSeconds = Tuning::ENEMY_CHARGE_COOLDOWN;
        attack.broadPhaseFilter.maxDistance = Tuning::ENEMY_CHARGE_HIT_RANGE;
        attack.damage = Tuning::ENEMY_CHARGE_DAMAGE;
        attack.sfx = "dragon_attack";
        return attack;
    }();
    return data;
}

//  敵の攻撃クリップ (dragon_attack.dae) で動かす攻撃かを判定する
//! @param  [in] kind 判定する攻撃の種類
//! @retval true  叩き付け、噛みつき、薙ぎ払い
//! @retval false 攻撃クリップを使わない攻撃
//! @detail 攻撃クリップは頭を持ち上げて地面へ振り下ろす1本だけで、体ごと回る尾回転、上を向いて火を吐く火球、走る突進とは形が合いません。
//!         それらは立ち姿勢か歩きのクリップに、首・あご・尾の構え (EnemyTellPose) を重ねて見せます。
inline bool EnemyAttackUsesAttackClip(EnemyAttackKind kind)
{
    return kind == EnemyAttackKind::Slam ||
        kind == EnemyAttackKind::Bite ||
        kind == EnemyAttackKind::Sweep;
}

//  攻撃判定の時間の間、毎フレーム当たりを判定する攻撃かを判定する
//! @param  [in] kind 判定する攻撃の種類
//! @retval true  尾回転と突進。判定時間の間ずっと当たりを判定する
//! @retval false 当たる瞬間に1回だけ当たりを判定する攻撃
//! @detail 尾回転は危険な向きが回転につれて動き、突進は体ごと走って危険な場所そのものが動くためです。
inline bool EnemyAttackHitsContinuously(EnemyAttackKind kind)
{
    return kind == EnemyAttackKind::TailSpin || kind == EnemyAttackKind::Charge;
}

//  当たり判定の基準の向きを、正面ではなく尾の向き (正面の反対) にする攻撃かを判定する
//! @param  [in] kind 判定する攻撃の種類
//! @retval true  尾回転
//! @retval false 正面を基準にする攻撃
inline bool EnemyAttackUsesTailArc(EnemyAttackKind kind)
{
    return kind == EnemyAttackKind::TailSpin;
}

//  尾回転の攻撃判定の時間 (回っている時間) を求める
//! @param  [in] halfTurns 半回転の回数。1〜ENEMY_SPIN_MAX_HALF_TURNS の範囲へ収めてから使う
//! @return 半回転の時間の合計に、半回転の間の一拍の時間を足した長さ（秒）
inline float EnemySpinActiveSeconds(int halfTurns)
{
    const int turns = std::clamp(halfTurns, 1, Tuning::ENEMY_SPIN_MAX_HALF_TURNS);
    return static_cast<float>(turns) * Tuning::ENEMY_SPIN_HALF_TURN_SECONDS +
        static_cast<float>(turns - 1) * Tuning::ENEMY_SPIN_PAUSE_SECONDS;
}

//--------------------------------------------------------------
//! 尾回転の進み具合。回っている最中か、半回転の間の一拍で止まっているか
//! @detail 回転、一拍、回転の区切りのどこにいるかを、当たり判定、敵AI、構えの姿勢で同じ計算結果から求めます。
//!         別々に計算すると、見た目は止まっているのに当たるようなずれが起きるためです。
//--------------------------------------------------------------
struct EnemySpinPhase
{
    float turnedHalfTurns = 0.0f; //!< 回った半回転の数。小数で 0〜halfTurns
    bool pausing = false;         //!< 半回転の間の一拍で止まっているか
    int segmentIndex = 0;         //!< 何回目の半回転か。0 始まり
    float segmentT = 0.0f;        //!< いまの区切りの進み具合 (0〜1)
};

//  半回転の進み (0〜1) から、体の向きの進み (0〜1) を求める
//! @param  [in] segmentT 半回転の進み。0〜1 の範囲へ収めてから使う
//! @return 体の向きの進み (0〜1)
//! @detail 尾回転の専用モーションを作る tools/blender_make_wyvern_tail_spin.py の spin_curve と同じ式で、式を変えるときは両方を合わせます。
//!         当たり判定と敵AIの向きを、モーションで見える体の向きと一致させるためです。
//!         拍ごとに浮いている対角の2本を運ぶ間だけ速く回り、足が着く所でいったん遅くなります。
//!         全体でも出だしと止まり際をなめらかにします。等速だと止まった瞬間が分からず、一拍おいたように見えないためです。
inline float EnemySpinTurnCurve(float segmentT)
{
    const auto smoothStep = [](float t)
    {
        t = std::clamp(t, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    };
    const float u = std::clamp(segmentT, 0.0f, 1.0f);
    const int beats = Tuning::ENEMY_SPIN_TURN_BEATS;
    const int beat = std::min(static_cast<int>(u * static_cast<float>(beats)), beats - 1);
    const float inBeat = u * static_cast<float>(beats) - static_cast<float>(beat);
    const float pulse = (static_cast<float>(beat) + smoothStep(inBeat)) / static_cast<float>(beats);
    return Tuning::ENEMY_SPIN_TURN_PULSE_SHARE * pulse + (1.0f - Tuning::ENEMY_SPIN_TURN_PULSE_SHARE) * smoothStep(u);
}

//  攻撃判定が出てからの経過時間と半回転の回数から、尾回転の進み具合を求める
//! @param  [in] activeTime 攻撃判定が出てからの経過時間（秒）
//! @param  [in] halfTurns  半回転の回数。1〜ENEMY_SPIN_MAX_HALF_TURNS の範囲へ収めてから使う
//! @return 尾回転の進み具合
inline EnemySpinPhase EnemySpinPhaseAt(float activeTime, int halfTurns)
{
    EnemySpinPhase out{};
    const int turns = std::clamp(halfTurns, 1, Tuning::ENEMY_SPIN_MAX_HALF_TURNS);
    float time = std::max(0.0f, activeTime);
    for (int index = 0; index < turns; ++index)
    {
        // 回っている最中の区間。最後の半回転は、時間を過ぎても回り切った状態に留めるため、ここで返す
        if (time < Tuning::ENEMY_SPIN_HALF_TURN_SECONDS || index == turns - 1)
        {
            out.segmentIndex = index;
            out.segmentT = std::clamp(time / Tuning::ENEMY_SPIN_HALF_TURN_SECONDS, 0.0f, 1.0f);
            out.turnedHalfTurns = static_cast<float>(index) + EnemySpinTurnCurve(out.segmentT);
            return out;
        }
        time -= Tuning::ENEMY_SPIN_HALF_TURN_SECONDS;
        // 半回転の間の一拍で止まっている区間
        if (time < Tuning::ENEMY_SPIN_PAUSE_SECONDS)
        {
            out.segmentIndex = index;
            out.segmentT = std::clamp(time / Tuning::ENEMY_SPIN_PAUSE_SECONDS, 0.0f, 1.0f);
            out.pausing = true;
            out.turnedHalfTurns = static_cast<float>(index + 1);
            return out;
        }
        time -= Tuning::ENEMY_SPIN_PAUSE_SECONDS;
    }
    out.segmentIndex = turns - 1;
    out.segmentT = 1.0f;
    out.turnedHalfTurns = static_cast<float>(turns);
    return out;
}

//  半回転の進み (0〜1) から、跳んでいる区間の中の進み (0〜1) を求める
//! @param  [in] segmentT 半回転の進み (0〜1)
//! @return 跳んでいる区間の中の進み (0〜1)。跳んでいない場合は負の値
inline float EnemySpinHopProgress(float segmentT)
{
    if (segmentT <= Tuning::ENEMY_SPIN_HOP_START || segmentT >= Tuning::ENEMY_SPIN_HOP_END)
        return -1.0f;
    return (segmentT - Tuning::ENEMY_SPIN_HOP_START) /
        (Tuning::ENEMY_SPIN_HOP_END - Tuning::ENEMY_SPIN_HOP_START);
}

//  尾回転の専用モーションのクリップの再生位置（クリップの秒）を求める
//! @param  [in] phase        攻撃の段階。0 は溜め、1 は判定、2 は隙
//! @param  [in] phaseTime    その段階に入ってからの経過時間（秒）
//! @param  [in] phaseSeconds その段階の実際の長さ（秒）。溜めと隙だけで使う
//! @param  [in] halfTurns    半回転の回数
//! @return クリップの再生位置（秒）
//! @detail クリップは tools/blender_make_wyvern_tail_spin.py で、ENEMY_SPIN_CLIP_* の長さを使って次の順に区切って作られています。
//!           溜め → 1回目の半回転 → 半回転1回の隙 | 一拍 → 2回目の半回転 → 半回転2回の隙
//!         一拍は1回目の半回転の終わり (着地) の続きとして作られているため、半回転2回のときは半回転1回の隙を飛ばして一拍へ移ります。
//!         どの区切りも、実際の長さ (溜め・隙は弱り具合などで変わる長さ、半回転と一拍は Tuning の長さ) に合わせてクリップの区切りの中で伸び縮みさせます。
//!         体の向きの回転 (物理) も半回転の進み (0〜1) で決まるため、伸び縮みさせてもクリップの回転と物理の向きはそろったままです。
inline float EnemySpinClipSeconds(int phase, float phaseTime, float phaseSeconds, int halfTurns)
{
    // クリップ上の区切りの長さ（クリップの秒）
    const float clipWindup = Tuning::ENEMY_SPIN_CLIP_WINDUP_SECONDS;
    const float clipTurn = Tuning::ENEMY_SPIN_CLIP_HALF_TURN_SECONDS;
    const float clipRecover = Tuning::ENEMY_SPIN_CLIP_RECOVERY_SECONDS;
    const float clipPause = Tuning::ENEMY_SPIN_CLIP_PAUSE_SECONDS;
    const float secondStart = clipWindup + clipTurn + clipRecover; // クリップ上の一拍の始まり（秒）
    // 実際の半回転と一拍の長さ（秒）
    const float turn = Tuning::ENEMY_SPIN_HALF_TURN_SECONDS;
    const float pause = Tuning::ENEMY_SPIN_PAUSE_SECONDS;
    const int turns = std::clamp(halfTurns, 1, Tuning::ENEMY_SPIN_MAX_HALF_TURNS);
    const auto stretch = [](float time, float actual, float authored)
    {
        return actual > 0.0f ? std::clamp(time / actual, 0.0f, 1.0f) * authored : std::min(time, authored);
    };
    if (phase <= 0)
        return stretch(phaseTime, phaseSeconds, clipWindup);
    if (phase == 1)
    {
        const float t = std::max(0.0f, phaseTime);
        if (t < turn || turns == 1)
            return clipWindup + stretch(t, turn, clipTurn);
        if (t < turn + pause)
            return secondStart + stretch(t - turn, pause, clipPause);
        return secondStart + clipPause + stretch(t - turn - pause, turn, clipTurn);
    }
    const float recoverStart = turns == 1 ? clipWindup + clipTurn : secondStart + clipPause + clipTurn;
    const float recoverTime = recoverStart + stretch(phaseTime, phaseSeconds, clipRecover);
    // 半回転1回の隙の終わりは、すぐ後ろの一拍の最初のキー (着地したばかりの姿勢) と同じ時刻になる
    // そこまで進めるとキーの間を補間して最後の一瞬だけ姿勢が飛ぶため、1つ手前のキーで止める
    constexpr float CLIP_KEY_SECONDS = 0.01f; // クリップのキーの間隔（秒）。クリップは100コマ/秒
    return turns == 1 ? std::min(recoverTime, secondStart - CLIP_KEY_SECONDS) : recoverTime;
}

//  1回の攻撃で当てられる回数を求める
//! @param  [in] kind          攻撃の種類
//! @param  [in] spinHalfTurns 尾回転の半回転の回数。尾回転以外では使わない
//! @param  [in] slamCombo     叩き付けが右と左の2連なら true。叩き付け以外では使わない
//! @return 当てられる回数。火球は 0、尾回転は半回転の回数、叩き付けの2連は 2、それ以外は 1
//! @detail 尾回転は半回転ごとに1回まで当たります。半回転の間に一拍あるため、1回目を受けても、吹き飛ばしの無敵が切れてから尾が来る2回目は避けられます。
//!         2回目が当たらない作りにすると、1回避けたら残りを無視してよくなり、回り切るまで踏み込まない読み合いが無くなります。
//!         叩き付けの2連も同じ理由で、右と左の振り下ろしで1回ずつ当たります。
inline int EnemyMaxHitsOf(EnemyAttackKind kind, int spinHalfTurns, bool slamCombo = false)
{
    // 火球の当たり判定は飛んでいく火球にあるため、敵の体では当てない
    if (kind == EnemyAttackKind::Fireball)
        return 0;
    if (kind == EnemyAttackKind::Slam && slamCombo)
        return 2;
    if (kind != EnemyAttackKind::TailSpin)
        return 1;
    return std::clamp(spinHalfTurns, 1, Tuning::ENEMY_SPIN_MAX_HALF_TURNS);
}

//  叩き付けの2連の判定時間を求める
//! @return 右の判定、間、左の判定を足した長さ（秒）
inline constexpr float EnemySlamComboActiveSeconds()
{
    return Tuning::ENEMY_ACTIVE * 2.0f + Tuning::ENEMY_SLAM_COMBO_GAP;
}

//  叩き付けの2連で、判定の開始から左の前脚の判定が出るまでの時間を求める
//! @return 判定の開始からの時間（秒）
inline constexpr float EnemySlamComboSecondStartSeconds()
{
    return Tuning::ENEMY_ACTIVE + Tuning::ENEMY_SLAM_COMBO_GAP;
}

//  叩き付けの2連で、判定の開始から左の前脚を振り上げ始めるまでの時間を求める
//! @return 判定の開始からの時間（秒）
//! @detail 振り上げている間に、敵はプレイヤーへ向き直って間合いを詰め直します。
//!         1発目は懐の相手から下がって間合いを取ってから振るため、1発目を避けて動いたプレイヤーには2発目が届かなくなるからです。
inline constexpr float EnemySlamComboSecondWindupStartSeconds()
{
    return EnemySlamComboSecondStartSeconds() - Tuning::ENEMY_SLAM_COMBO_SECOND_WINDUP;
}

//--------------------------------------------------------------
//! 叩き付けの2連で、判定の開始からの経過時間がどちらの振り下ろしにあたるか
//! @detail 戦闘判定とアニメーションで同じ区切りを使い、見えている振り下ろしと当たる時間をそろえます。
//--------------------------------------------------------------
struct EnemySlamComboPhase
{
    int segmentIndex = 0;             //!< 0 が右の前脚、1 が左の前脚
    bool pausing = false;             //!< 右の判定が消えてから左の判定が出るまでの間。この間は当てない
    float segmentStartSeconds = 0.0f; //!< いまの振り下ろしの判定が出た時刻（判定の開始からの秒）
};

//  判定の開始からの経過時間から、2連のどちらの振り下ろしにあたるかを求める
//! @param  [in] activeTime 攻撃判定が出てからの経過時間（秒）
//! @return 叩き付けの2連の進み具合
inline EnemySlamComboPhase EnemySlamComboPhaseAt(float activeTime)
{
    EnemySlamComboPhase out{};
    const float secondStart = EnemySlamComboSecondStartSeconds();
    if (activeTime >= secondStart)
    {
        out.segmentIndex = 1;
        out.segmentStartSeconds = secondStart;
        return out;
    }
    out.pausing = activeTime > Tuning::ENEMY_ACTIVE;
    return out;
}

//  攻撃が当たらない懐の距離を求める
//! @param  [in] kind 攻撃の種類
//! @return 尾回転は ENEMY_SPIN_MIN_HIT_RANGE (これより近いと尾は頭上を通る)。それ以外は 0
inline float EnemyMinHitRangeOf(EnemyAttackKind kind)
{
    return kind == EnemyAttackKind::TailSpin ? Tuning::ENEMY_SPIN_MIN_HIT_RANGE : 0.0f;
}

//  攻撃の種類に対応する攻撃データを取得する
//! @param  [in] kind 攻撃の種類
//! @return 攻撃データ。範囲外の値は叩き付けのデータ
inline const AttackData& EnemyAttackOf(EnemyAttackKind kind)
{
    switch (kind)
    {
    case EnemyAttackKind::TailSpin: return EnemyTailSpinAttack();
    case EnemyAttackKind::Fireball: return EnemyFireballAttack();
    case EnemyAttackKind::Charge:   return EnemyChargeAttack();
    case EnemyAttackKind::Bite:  return EnemyBiteAttack();
    case EnemyAttackKind::Sweep: return EnemySweepAttack();
    case EnemyAttackKind::Slam:
    default:                     return EnemyBasicAttack();
    }
}

//  敵の大きさに合わせて、間合い・攻撃の届く距離・移動の速さを伸ばす倍率を取得する
//! @return 書き換えられる参照。既定値は 1
//! @detail Tuning の距離と速さは、背中の高さ約17の敵で決めた値です。大型のモデルは頭や爪が届く距離も歩幅も同じ割合で大きくなります。
//!         Tuning の値は変えずに、敵と相手の距離をこの倍率で割り、敵が動く量にこの倍率を掛けます。時間 (予兆・判定・隙) は変えません。
inline float& EnemyReachScale()
{
    static float scale = 1.0f;
    return scale;
}

//  攻撃の種類に対応する、敵の攻撃クリップの区間と再生速度を取得する
//! @param  [in] kind 攻撃の種類
//! @return 攻撃クリップの区間と再生速度
//! @detail 戦闘判定の予兆・判定・隙の長さと、アニメーションの再生位置を、同じ区間から求めます。
//!         別々に持つと、見えている振り下ろしと実際に当たる瞬間がずれるためです。
inline const Tuning::EnemyAttackClip& EnemyAttackClipOf(EnemyAttackKind kind)
{
    switch (kind)
    {
    case EnemyAttackKind::Bite:  return Tuning::ENEMY_BITE_CLIP;
    case EnemyAttackKind::Sweep: return Tuning::ENEMY_SWEEP_CLIP;
    // 尾回転・火球・突進は攻撃クリップを使わない (EnemyAttackUsesAttackClip) が、
    // 呼ばれた場合に備えて叩き付けの区間を返す
    case EnemyAttackKind::TailSpin:
    case EnemyAttackKind::Fireball:
    case EnemyAttackKind::Charge:
    case EnemyAttackKind::Slam:
    default:                     return Tuning::ENEMY_SLAM_CLIP;
    }
}

//  攻撃判定が出ている間の踏み込みの速さを取得する
//! @param  [in] kind 攻撃の種類
//! @return 踏み込みの速さ（単位/秒）
inline float EnemyLungeSpeedOf(EnemyAttackKind kind)
{
    switch (kind)
    {
    case EnemyAttackKind::TailSpin: return Tuning::ENEMY_SPIN_LUNGE_SPEED;
    // 火球はその場で吐く。突進の走りは敵AIで加速と減速を付けて動かすため、ここは最高速を返す
    case EnemyAttackKind::Fireball: return 0.0f;
    case EnemyAttackKind::Charge:   return Tuning::ENEMY_CHARGE_SPEED;
    case EnemyAttackKind::Bite:  return Tuning::ENEMY_BITE_LUNGE_SPEED;
    case EnemyAttackKind::Sweep: return Tuning::ENEMY_SWEEP_LUNGE_SPEED;
    case EnemyAttackKind::Slam:
    default:                     return Tuning::ENEMY_LUNGE_SPEED;
    }
}

//  狙った地面までの距離に合わせた火球の速さを取得する
//! @param  [in] distance 口から狙った地面までの距離（ワールドの長さ）
//! @return 火球の速さ（単位/秒）。遠いほど速い
inline float EnemyFireballSpeedOf(float distance)
{
    return std::clamp(
        distance / Tuning::ENEMY_FIREBALL_FLIGHT_SECONDS,
        Tuning::ENEMY_FIREBALL_MIN_SPEED,
        Tuning::ENEMY_FIREBALL_MAX_SPEED);
}

//  攻撃判定が出始めてからダメージが出るまでの時間を取得する
//! @param  [in] kind 攻撃の種類
//! @return ダメージが出るまでの時間（秒）。火球と突進は 0
inline float EnemyFirstHitTimeOf(EnemyAttackKind kind)
{
    switch (kind)
    {
    case EnemyAttackKind::TailSpin: return Tuning::ENEMY_SPIN_FIRST_HIT_TIME;
    case EnemyAttackKind::Fireball:
    case EnemyAttackKind::Charge:   return 0.0f;
    case EnemyAttackKind::Bite:  return Tuning::ENEMY_BITE_FIRST_HIT_TIME;
    case EnemyAttackKind::Sweep: return Tuning::ENEMY_SWEEP_FIRST_HIT_TIME;
    case EnemyAttackKind::Slam:
    default:                     return Tuning::ENEMY_FIRST_HIT_TIME;
    }
}

//  当たり判定の左右の広さを取得する
//! @param  [in] kind 攻撃の種類
//! @return 正面からの片側角度（ラジアン）。敵の正面方向とプレイヤーへの方向の角度差がこの値以内なら当たる
//! @detail 距離だけで判定すると横へ回り込んでも当たり、予兆の形を見て回り込むか回避するかの選択が意味を持たなくなります。
inline float EnemyHitHalfAngleOf(EnemyAttackKind kind)
{
    switch (kind)
    {
    case EnemyAttackKind::TailSpin: return Tuning::ENEMY_SPIN_HIT_HALF_ANGLE;
    case EnemyAttackKind::Charge:   return Tuning::ENEMY_CHARGE_HIT_HALF_ANGLE;
    case EnemyAttackKind::Fireball: return 0.0f;
    case EnemyAttackKind::Bite:  return Tuning::ENEMY_BITE_HIT_HALF_ANGLE;
    case EnemyAttackKind::Sweep: return Tuning::ENEMY_SWEEP_HIT_HALF_ANGLE;
    case EnemyAttackKind::Slam:
    default:                     return Tuning::ENEMY_HIT_HALF_ANGLE;
    }
}

//--------------------------------------------------------------
//! プレイヤーが吹き飛ばされる強さ
//--------------------------------------------------------------
struct KnockbackData
{
    float speed = 0.0f;   //!< 初速（単位/秒）
    float seconds = 0.0f; //!< 飛ばされている時間（秒）
};

//  敵の攻撃を受けたときの吹き飛ばしの強さを取得する
//! @param  [in] kind 攻撃の種類
//! @return 吹き飛ばしの初速と時間
inline KnockbackData EnemyKnockbackOf(EnemyAttackKind kind)
{
    switch (kind)
    {
    case EnemyAttackKind::TailSpin:
        return { Tuning::ENEMY_SPIN_KNOCKBACK_SPEED, Tuning::ENEMY_SPIN_KNOCKBACK_SECONDS };
    case EnemyAttackKind::Fireball:
        return { Tuning::ENEMY_FIREBALL_KNOCKBACK_SPEED, Tuning::ENEMY_FIREBALL_KNOCKBACK_SECONDS };
    case EnemyAttackKind::Charge:
        return { Tuning::ENEMY_CHARGE_KNOCKBACK_SPEED, Tuning::ENEMY_CHARGE_KNOCKBACK_SECONDS };
    case EnemyAttackKind::Bite:
        return { Tuning::ENEMY_BITE_KNOCKBACK_SPEED, Tuning::ENEMY_BITE_KNOCKBACK_SECONDS };
    case EnemyAttackKind::Sweep:
        return { Tuning::ENEMY_SWEEP_KNOCKBACK_SPEED, Tuning::ENEMY_SWEEP_KNOCKBACK_SECONDS };
    case EnemyAttackKind::Slam:
    default:
        return { Tuning::ENEMY_KNOCKBACK_SPEED, Tuning::ENEMY_KNOCKBACK_SECONDS };
    }
}

//  攻撃の種類のデバッグ表示用の日本語名を取得する
//! @param  [in] kind 攻撃の種類
//! @return 日本語名
//! @detail HUD は英字で統一しているため、EnemyAttackDisplayName とは別に持ちます。デバッグ表示は開発者が読むため日本語にします。
inline const char* EnemyAttackDebugName(EnemyAttackKind kind)
{
    switch (kind)
    {
    case EnemyAttackKind::TailSpin: return "尾回転";
    case EnemyAttackKind::Fireball: return "火球";
    case EnemyAttackKind::Charge:   return "突進";
    case EnemyAttackKind::Bite:  return "噛みつき";
    case EnemyAttackKind::Sweep: return "薙ぎ払い";
    case EnemyAttackKind::Slam:
    default:                     return "叩き付け";
    }
}

//  予兆を HUD へ表示するときの短い英字の名前を取得する。プレイヤーが次に来る攻撃を読む手がかりにする
//! @param  [in] kind 攻撃の種類
//! @return 英字の名前
inline const char* EnemyAttackDisplayName(EnemyAttackKind kind)
{
    switch (kind)
    {
    case EnemyAttackKind::TailSpin: return "TAIL SPIN";
    case EnemyAttackKind::Fireball: return "FIREBALL";
    case EnemyAttackKind::Charge:   return "CHARGE";
    case EnemyAttackKind::Bite:  return "QUICK BITE";
    case EnemyAttackKind::Sweep: return "WIDE SWEEP";
    case EnemyAttackKind::Slam:
    default:                     return "HEAVY SLAM";
    }
}
}    // namespace Combat
