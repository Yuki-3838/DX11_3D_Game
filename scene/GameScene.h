//----------------------------------------------------------------------------
//! @file   GameScene.h
//! @brief  ドラゴンとの一騎打ちを進める戦闘の場面
//! @detail 飛来の場面・登場演出・戦闘・決着の演出までを1つの場面で扱います。
//----------------------------------------------------------------------------
#pragma once

#include <memory>
#include <array>
#include <future>
#include <cstdint>
#include <vector>
#include <string>
#include <unordered_map>
#include "../system/SceneClassFactory.h"
#include "../system/IScene.h"
#include "../system/C3DShape.h"
#include "../system/CShader.h"
#include "../system/WeaponTrail.h"
#include "../system/ArenaFloor.h"
#include "../system/ArenaOutskirts.h"
#include "../system/ArenaWallVisual.h"
#include "../system/AttackTimelineEditor.h"
#include "../system/HitEffect.h"
#include "../system/EnemyFireball.h"
#include "../system/EnemyDrool.h"
#include "../system/EnemyMotionEffects.h"
#include "../system/FlightBackdrop.h"
#include "../system/MotionBlur.h"
#include "../system/RoarScreenDistortion.h"
#include "../system/ThirdPersonCamera.h"
#include "../system/CAnimationMesh.h"
#include "../system/CAnimationData.h"
#include "../system/CCharacterAnimator.h"
#include "../system/BoneCombMatrix.h"
#include "../system/collision.h"
#include "../system/OneVsOneCombat.h"
#include "../system/FootLock.h"
#include "../system/EnemyModelProfile.h"
#include "../system/EnemyPreload.h"
#include "../gameobject/player.h"
#include "../gameobject/field.h"
#include "../gameobject/wall.h"
#include "../gameobject/enemy.h"
#include "../system/AutoPlayer.h"

//============================================================================
//! ドラゴンとの戦闘の場面
//! @detail プレイヤーと敵の更新・描画、カメラ、当たり判定の形、演出、デバッグ表示を持ちます。
//!         F6 で攻撃のタイムラインエディターを開けます。
//============================================================================
class GameScene : public IScene
{
public:
    static constexpr uint8_t INITIAL_WALLNUM = 0;
    static constexpr uint8_t INITIAL_ENEMYNUM = 1;

    explicit GameScene();
    void update(uint64_t deltatime) override;
    void draw(uint64_t deltatime) override;
    void init() override;
    void dispose() override;

    player* getplayer();

    //  デバッグ表示を1つのウィンドウのタブにまとめて描く。項目ごとに別のウィンドウにすると、画面中に散らばってゲーム画面がほとんど見えなくなるため
    void DrawDebugWindow();
    void DebugWalls();
    void DebugEnemies();
    void DebugPlayerSRT();
    void DebugCamera();
    void DebugCombat();
    void DebugCollision();

    //  当たり判定の3D上のラベル。タブの選択状態に関わらず描くため、
    //  タブの中身とは別の関数に分けている
    void DrawCollisionWorldLabels();

    //  調整用。dev_settings.ini の enemy_hp を試合開始時の敵の体力にする
    //  弱り具合(疲れ・瀕死)の見た目を、長い戦闘をしなくても確かめられるようにする
    void ApplyDebugEnemyStartHp();
    void DebugAudio();
    void UpdateEnemyAnimation(float deltaSeconds = 0.0f);
    void StartEnemyIntro();
    void UpdateEnemyIntro(float deltaSeconds);
    void DrawEnemyIntroOverlay();
    //  カットシーンが終わった後も続く登場の咆哮を進める。戦闘の敵の更新の前に毎フレーム呼ぶ
    //! @return 竜がまだ吠えていて、敵の AI を止めておく場合は true
    bool UpdateEnemyIntroRoarTail(float deltaSeconds);
    //  登場の咆哮を終え、竜を戦闘の動きへ移す
    //! @param  [in] interrupted 吠え終わる前に怯んだ・倒れたなどで打ち切った場合は true。声と衝撃波を止める
    void FinishEnemyIntroRoarTail(bool interrupted);
    //  竜の動きを、登場の立ち姿から戦闘の歩きへつなぎ始める
    void BeginEnemyBattleAnimation();

    //  一時停止中の表示(画面を少し暗くして「一時停止」と再開のボタン名を出す)
    void DrawPauseOverlay();
    void DrawGameplayHud();
    void UpdateArenaCameraCollision();

    //  敵の体がカメラとプレイヤーの間に入る場合の、許容できるカメラ距離を返す
    //  遮蔽が無ければ desiredDistance をそのまま返す
    float CalcEnemyOccludedCameraDistance(float desiredDistance) const;

    //  描画されている敵の、足元の高さと見た目の高さ(ワールド単位)
    //  ドラゴンのモデルは寝た向きで作られ、描画時にX軸へ90度起こしているので、
    //  ローカルの境界ボックスのY寸法は高さではなく体の長さになる。境界ボックスの角を描画と同じ変換で動かして測る
    void GetEnemyVisualVerticalExtent(float& bottomY, float& height) const;
    void UpdateGameplayCamera(float deltaSeconds = 0.0f);

    //  攻撃(コンボの各段)の出だしに、プレイヤーを入力方向(無ければロックオン中の敵)へ向ける
    void AimPlayerAttack();

    //  画面右下の操作説明。ゲームパッドがつながっていればパッドの表記にする
    void DrawControlGuide();
    bool m_showControlGuide = true;
    void UpdateCombatCameraDistance(float deltaSeconds);

    //--------------------------------------------------------------
    //! @name 攻撃のタイムライン(F6のエディターと、ゲーム中のイベント)
    //--------------------------------------------------------------
    //!@{

    void OpenTimelineEditor();
    void CloseTimelineEditor();

    //  エディターを開いている間の更新。ゲームは止め、プレイヤーを再生位置の姿勢にする
    void UpdateTimelineEditor(float deltaSeconds);

    //  プレイヤーを、技のクリップの指定した時刻の姿勢・位置にする(プレビュー)
    void PoseTimelinePreview(Combat::PlayerAttackSlot slot, float clipSeconds);

    //  プレビューで、いまの技を始める位置と向き。コンボを通して再生しているなら、前の段の踏み込みの分だけ前
    SRT TimelinePreviewBaseSrt() const;

    //  コンボの最初の段を始める位置と向き。「敵の前に立つ」なら、敵を向いて間合いの位置に立つ
    SRT TimelinePreviewStartSrt() const;

    //  クリップ全体を細かく区切って姿勢を作り、剣先の通り道・速さ・敵に当たる区間を求める
    void RecomputeTimelineAnalysis();

    //  エディターを開いている間の3D表示(剣先の通り道・剣の箱)
    void DrawTimelineEditor3D();

    //  技のクリップ(Combat::EditablePlayerAttack(slot).clipFile)を読み込み直す
    bool ReloadAttackClip(Combat::PlayerAttackSlot slot);

    //  タイムラインのイベント(効果音・カメラの揺れ・火花)を起こす
    void FireTimelineEvent(const Combat::TimelineEvent& event);

    //  ゲーム中、再生している技のクリップの時刻を見て、イベントを起こし、剣の軌跡を出す
    void UpdateAttackTimelineEvents();

    //  技を始めたときに呼ぶ。どの技のタイムラインを見るかを覚える
    void BeginAttackTimeline(Combat::PlayerAttackSlot slot);

    AttackTimelineEditor m_timelineEditor;
    AttackTimelineEditor::Analysis m_timelineAnalysis;
    int m_timelineAnalysisRevision = -1;
    Combat::PlayerAttackSlot m_timelineAnalysisSlot = Combat::PlayerAttackSlot::Weak1;

    //! 剣先と刃の根元の通り道(ワールド座標)と、それぞれのクリップの時刻
    std::vector<Vector3> m_timelinePathTips;
    std::vector<Vector3> m_timelinePathBases;
    std::vector<float> m_timelinePathTimes;

    //! エディターを開いた瞬間のプレイヤーの位置と向き。プレビューの踏み込みはここから足し、閉じたら戻す
    SRT m_timelineSavedPlayerSrt{};
    float m_timelineSavedGroundOffsetY = 0.0f;
    bool m_timelineBladeHitsEnemy = false;
    bool m_timelineEditorWasOpen = false;

    //! 保存せずにエディターを閉じたときの注意を、画面に出しておく残り時間(秒)
    float m_timelineUnsavedNoticeTime = 0.0f;

    //! エディターのカメラ(右ドラッグで回り込む・ホイールで寄る)
    float m_timelineCameraYaw = 0.0f;
    float m_timelineCameraPitch = 0.22f;
    float m_timelineCameraDistance = 75.0f;

    //! エディターではカメラを直接置くので、揺れはここで作る
    float m_timelineShakeTime = 0.0f;
    float m_timelineShakeDuration = 0.0f;
    float m_timelineShakeStrength = 0.0f;

    //! ゲーム中のイベント: いま再生している技と、前のフレームに見たクリップの時刻
    Combat::PlayerAttackSlot m_playingAttackSlot = Combat::PlayerAttackSlot::Weak1;
    float m_lastAttackEventClipTime = -1.0f;
    bool m_attackTimelineActive = false;

    //!@}

    //  平行光源から見た深度を書き込み、キャラクターの形をした影を作る
    void RenderShadowMap();

    //  outOrthoSize: 影を掛ける範囲の一辺(ワールド単位)。テクセルの大きさを求めるのに使う
    Matrix4x4 BuildLightViewProjection(float* outOrthoSize = nullptr) const;

    //  キャラクターの動きを速度バッファへ描き、今の画面へブラーを掛ける
    //  剣の軌跡や火花までぼけないよう、キャラクターを描いた直後に呼ぶ
    void RenderCharacterMotionBlur();

private:
    ThirdPersonCamera m_camera;
    std::unique_ptr<CAnimationMesh> m_playerAnimationMesh;
    std::unique_ptr<CAnimationMesh> m_enemyAnimationMesh;
    CCharacterAnimator m_playerAnimator;
    BoneCombMatrix m_playerBoneComb;
    BoneCombMatrix m_enemyBoneComb;
    std::unique_ptr<CAnimationData> m_enemyAnimationData;

    //! タイトル・リザルトの間に裏で読んでおいた敵のモデルとクリップ(init の間だけ持つ)
    std::unique_ptr<EnemyPreloadData> m_enemyPreloaded;
    CAnimationData m_playerAnimationData;
    aiAnimation* m_playerWalkAnimation = nullptr;
    aiAnimation* m_enemyIdleAnimation = nullptr;
    aiAnimation* m_enemyWalkAnimation = nullptr;
    aiAnimation* m_enemyAttackAnimation = nullptr;
    aiAnimation* m_enemyDieAnimation = nullptr;

    //! 敵のモデル(Wyvern が置いてあれば Wyvern、無ければ Cethiel のドラゴン)。骨の名前・拡大率・クリップを持つ
    const EnemyModelProfile* m_enemyProfile = &GetCethielDragonProfile();

    //! 敵の拡大率。モデルの値に dev_settings.ini の enemy_scale(倍率)を掛けたもの
    float m_enemyModelScale = 60.0f;
    aiAnimation* m_enemyRunAnimation = nullptr;
    aiAnimation* m_enemyFlyAnimation = nullptr;
    aiAnimation* m_enemyRoarAnimation = nullptr;

    //! クリップの切り替え(羽ばたき→咆哮、咆哮→歩きなど)を、直前の姿勢から短くつなぐ
    static constexpr float ENEMY_CLIP_SWITCH_BLEND_SECONDS = 0.30f;
    bool m_enemyGenericBlend = false;
    aiAnimation* m_enemyPreviousTimeDrivenClip = nullptr;

    //  咆哮のクリップの再生位置(クリップの秒)。咆哮でなければ負
    float EnemyRoarClipTime(enemy::MotionState state) const;

    //! 攻撃ごとの専用クリップ(叩き付け・噛みつき・薙ぎ払い)。無ければ共通の攻撃クリップを使う
    std::array<aiAnimation*, 3> m_enemyAttackClipAnimations{};

    //! 歩き・走りの再生の速さを実際の移動の速さに合わせるため、敵の水平の速さを測る
    Vector3 m_enemyLocomotionPreviousPosition{};
    bool m_enemyLocomotionPreviousValid = false;
    float m_enemyLocomotionSpeed = 0.0f;

    //! 正面へ進んでいる速さ(後ろへ下がっているときは負)。下がる間は歩きのクリップを逆に流す
    float m_enemyForwardSpeed = 0.0f;

    //! 体の向きが回っている速さ(ラジアン/秒。左回りが正)。踏み替えのクリップの速さと、尾の遅れに使う
    float m_enemyPreviousYaw = 0.0f;
    float m_enemyYawRate = 0.0f;

    //! 向き直りで使う踏み替えのクリップの向き(+1 左回り / -1 右回り)。回りが遅い瞬間にちらつかないよう覚えておく
    float m_enemyTurnClipSign = 1.0f;

    //! その場で足を踏み替えて回るクリップ(Wyvern)。無ければ歩きを速く回す
    aiAnimation* m_enemyTurnLeftAnimation = nullptr;
    aiAnimation* m_enemyTurnRightAnimation = nullptr;

    //! 尾回転のモーション(左回り・右回り)。体の向きの回転まで入っている(enemy::setTailSpinFromClip)
    aiAnimation* m_enemyTailSpinAnimations[2]{};

    //! 前の更新で尾回転のモーションを当てていたか(抜けるときのつなぎの始まりを差し替えるため)
    bool m_enemyTailSpinClipWasActive = false;

    //! 尾回転のモーションを最後に当てていたときの状態(隙まで流しきったか、回っている途中で抜けたかを見分ける)
    enemy::MotionState m_enemyTailSpinClipLastState = enemy::MotionState::Approach;

    //! 尾回転のモーションを途中で抜けたつなぎの間か(enemy::setSpinExitYawWeight で描く向きを合わせる)
    bool m_enemySpinExitBlend = false;

    //! 描く向きを合わせる割合 = m_enemySpinExitYawScale × (1 − つなぎの進み)
    //! つなぎの途中で次のつなぎが始まると(咆哮の入りなど)、つなぎ元はその時点の混ざった姿勢になり、
    //! 体の回転はもう一部しか残っていない。そのときの割合を引き継がないと、描く向きだけが回り始めの向きへ戻り、
    //! 体がぐるりと回ってから戻った(記録で6フレームの間に約130°)
    float m_enemySpinExitYawScale = 1.0f;
    float m_enemySpinExitYawWeightLast = 0.0f;

    //! 画面に描いた体の向き(後ろ脚の付け根の左右を結ぶ線の向き、ワールドの水平の角度)。前の更新の値
    //! 尾回転のクリップは体の向きの回転まで入っていて、回っている途中のクリップの向きは物理の向きと少しずれる
    //! (回る向きを合わせた後の記録で最大約5°。合わせる前は回る向きが逆で、最大約140°ずれていた)。途中で抜けるときは、
    //! 物理の向きを画面に描いていた向きへ合わせてからつなぐ(ずれたまま抜けると、つなぎの間に体がその分回る)
    float m_enemyLastHipHeading = 0.0f;
    bool m_enemyLastHipHeadingValid = false;

    //! 上の角度と物理の向きの差(立ち姿勢のときの値。尾回転の溜めの間に測る)
    float m_enemySpinHeadingOffset = 0.0f;
    bool m_enemySpinHeadingOffsetValid = false;

    //! 尾回転を途中で抜けるときのつなぎの長さ。怯みのつなぎ(0.06秒)のままだと、浮かせた前足が4フレームで床へ落ちた
    static constexpr float ENEMY_SPIN_INTERRUPT_BLEND_SECONDS = 0.15f;

    //! 怯み(Damage)・威嚇(Scream2)・瀕死の歩き(crawl)。無いモデルは nullptr
    aiAnimation* m_enemyDamageAnimation = nullptr;
    aiAnimation* m_enemyThreatAnimation = nullptr;
    aiAnimation* m_enemyWeakWalkAnimation = nullptr;
    static constexpr float ENEMY_DAMAGE_BLEND_SECONDS = 0.06f;

    //! 待機・歩き・走り・踏み替えの切り替えのつなぎ。攻撃の入り(0.14秒)より長く、重い体が移り変わる感じを出す
    static constexpr float ENEMY_LOCOMOTION_BLEND_SECONDS = 0.32f;

    //! 尾回転で脚を踏み替え始めるときのつなぎ。半回転が0.42秒と短いので、つなぎも短くする
    static constexpr float ENEMY_SPIN_LEG_BLEND_SECONDS = 0.10f;

    //--------------------------------------------------------------
    //! @name 生き物らしさの二次的な動き(首と尾)
    //! @detail クリップの上から、首はハンターを目で追い、尾は体の回転に遅れてついてきます(止まると振り戻ります)。
    //!         攻撃の予兆・判定の間は構え(EnemyTellPose)の形を崩さないよう、効きを0へ落とします。
    //--------------------------------------------------------------
    //!@{

    float m_enemySecondaryWeight = 0.0f;
    float m_enemyLookYaw = 0.0f;
    float m_enemyTailLag = 0.0f;
    float m_enemyTailLagVelocity = 0.0f;
    float m_enemyTailTip = 0.0f;
    float m_enemyTailTipVelocity = 0.0f;

    //! 息づかい(胸の上下・首・口)。呼吸の進み具合(0〜1)・効き・息の上がり具合(攻撃・走りで上がる)
    float m_enemyBreathPhase = 0.0f;

    //! 向き直りの間に尾を持ち上げる量(ならした値)
    float m_enemyTurnTailLift = 0.0f;

    //! 突進の溜めで後ろ足が土を蹴った回数(揺するたびに1回。同じ揺すりで2度出さないため)
    int m_enemyChargeKickCount = -1;
    float m_enemyBreathWeight = 0.0f;
    float m_enemyExertion = 0.0f;

    //! 吸い込みの深さ(0〜1。撮影の記録用)
    float m_enemyInhale = 0.0f;

    //! 止まる・動き出すときに胸がのめる・残る量(ばね)
    float m_enemyBrakeLean = 0.0f;
    float m_enemyBrakeLeanVelocity = 0.0f;
    float m_enemyPreviousForwardSpeed = 0.0f;

    //! よだれ。次に垂れるまでの時間、口の中に次の糸を張るまでの時間、間隔の揺らぎ
    float m_enemyDroolTimer = 0.0f;
    float m_enemyDroolWebTimer = 0.0f;
    float m_droolJitter = 0.37f;
    void UpdateEnemyDrool(float deltaSeconds);

    //!@}

    //--------------------------------------------------------------
    //! @name 尾回転の足の固定と踏み替え
    //! @detail 体は半回転0.42秒で回るのに、踏み替えのクリップの足運びはその数分の1の速さなので、
    //!         クリップのままだと4本の足が地面の上を流れ、回転攻撃で足が滑って見えます。
    //!         地面に着いた足はワールドのその場所へIKで留め、クリップの足の位置から離れすぎたら
    //!         足を持ち上げて素早く次の場所へ踏み出します(軸足で踏ん張りながら、足を踏み鳴らして回ります)。
    //--------------------------------------------------------------
    //!@{

    //--------------------------------------------------------------
    //! 尾回転の間の、足1本ごとの固定と踏み替えの状態
    //--------------------------------------------------------------
    struct EnemyPlantedFoot
    {
        bool planted = false;    //!< 地面に着いてその場に留まっている
        bool stepping = false;    //!< 持ち上げて次の場所へ運んでいる
        Vector3 plantWorld{};    //!< 着いている場所(ワールド。高さは使わない)
        Vector3 stepFrom{};    //!< 踏み出した場所
        Vector3 landWorld{};    //!< 着く場所(運び終えたら決まる)
        float stepTime = 0.0f;

        //! 着いてからの時間(着いた直後にまた持ち上げないように)
        float plantedTime = 0.0f;

        //! 前足を浮かせている具合(0〜1)。体が勢いよく回る間、前足は地面から浮かせて後ろ足を軸に回り、
        //! 回り終わりの一拍で叩きつける(地面に留めたまま毎秒600°で回ると、翼の腕がねじれて翼膜が床へ刺さった)
        float air = 0.0f;

        //! この浮かせの間に一番浮いた具合(浮かせ始めの位置から、体についていく位置へ移す割合)
        float airReach = 0.0f;

        Vector3 airFrom{};    //!< 浮かせ始めたときの足の場所
        Vector3 lastGoal{};    //!< 前回の更新で足を置いた場所(ワールド)
        bool hasLastGoal = false;

        //! 足(足首)のワールドでの向き。地面に着いている間は向きも留める
        //! (位置だけ留めると、体が回る分だけ足が指の付け根を軸に床の上で回り、滑って見えた)
        Quaternion plantRot{};    //!< 着いている足の向き
        Quaternion stepFromRot{};    //!< 踏み出したときの向き
        Quaternion landRot{};    //!< 着くときの向き(運び終えたら決まる)
        Quaternion airFromRot{};    //!< 浮かせ始めたときの向き
        Quaternion lastRot{};    //!< 前回の更新で足に与えた向き
        bool hasRot = false;

        //! 尾回転の跳び(4本とも地面から離れて空中で回る)の途中か
        bool hopping = false;
    };
    EnemyPlantedFoot m_enemyPlantedFeet[4]{};

    //! 前の更新で足(つま先)があった場所(ワールド)。固定を始めるときにここへ留める
    Vector3 m_enemyFootLastWorld[4]{};
    bool m_enemyFootLastWorldValid[4]{};

    //! 前の更新の足(足首)のワールドでの向き。固定を始めるときは向きもここに留める
    Quaternion m_enemyFootLastRot[4]{};
    bool m_enemyFootLastRotValid[4]{};

    //! 固定の効き(0〜1)。回り始めで上げ、回り終わって足を元の位置へ戻してから下げる
    float m_enemyFootPlantWeight = 0.0f;

    //! 回り終わってからの時間(足を戻しきれなくても、これを過ぎたら固定を外す)
    float m_enemyFootPlantReleaseTime = 0.0f;

    //! 前回の更新のモデル→ワールドの変換(足の位置が体の回転でどれだけ動いたかを求める)
    Matrix4x4 m_enemyPrevModelToWorld{};
    bool m_enemyPrevModelToWorldValid = false;

    //! 撮影の記録用: 踏み替えた回数と、地面に着いている足がワールドで動いた速さの最大(前回の記録から)
    int m_enemyFootStepCount = 0;
    float m_enemyFootSlideMax = 0.0f;
    float m_enemyFootPlantErrorMax = 0.0f;

    //! 前の更新の接地の高さ(足を全部持ち上げている間はこれを保つ)
    float m_enemyHeldGroundOffsetY = 0.0f;
    bool m_enemyHeldGroundOffsetValid = false;

    //! 一番速く滑った足(ENEMY_FOOT_BONES の並び)
    int m_enemyFootSlideFoot = -1;

    Vector3 m_enemyFootPrevWorld[4]{};
    Vector3 m_enemyAnklePrevWorld[4]{};
    bool m_enemyFootPrevValid = false;

    //! 足の固定を使うか(dev_settings.ini の enemy_foot_plant=0 で切って、前と比べられる)
    bool m_enemyFootPlantEnabled = true;
    static constexpr float ENEMY_FOOT_STEP_SECONDS = 0.12f;

    //  hopProgress: 尾回転で跳んでいる区間の中の進み(0〜1)。跳んでいなければ負
    //  turnInPlace: その場で向き直っている(尾回転より遅く回るので、大きくゆっくり踏み替える)
    //  plantMask: 地面に留める足。ビット 0〜3 が前左・前右・後左・後右。外した足はクリップの動きのまま描く
    void ApplyEnemyFootPlant(bool active, bool frontAirborne, float hopProgress, bool turnInPlace, float deltaSeconds,
        unsigned plantMask = ENEMY_ALL_FEET_MASK);

    static constexpr unsigned ENEMY_ALL_FEET_MASK = 0x0Fu;    //!< ApplyEnemyFootPlant で4本とも地面に留める

    //! 叩き付けの2連の2発目で地面に留める足。左右反転した姿勢で振り上げる前左の足 (ビット 0) だけを外す
    static constexpr unsigned ENEMY_SLAM_COMBO_PLANT_MASK = 0x0Eu;

    //! 足を留めている間に使っている plantMask。留めるのをやめて足を元の位置へ戻していく間も、同じ足の組を扱う
    unsigned m_enemyFootPlantMask = ENEMY_ALL_FEET_MASK;

    //! 向き直りの踏み替えにかける時間(秒)と、踏み出すまでに足が離れる距離(脚の長さに対する割合)
    //! dev_settings.ini の enemy_turn_step_seconds / enemy_turn_step_distance で調整できる
    float m_enemyTurnStepSeconds = 0.20f;

    //! 足の固定を、向き直りの終わりとして外している途中か(踏み戻しを待たずに、次の攻撃のモーションへ足を渡す)
    bool m_enemyFootPlantTurnRelease = false;

    //! 足の固定(IK)をかける前の、クリップのままの足(指の付け根)の位置(モデル空間)
    //! 向き直りの間は、体の高さをこれで決める(IKで持ち上げた足・留めた足の高さに引っ張られないように)
    Vector3 m_enemyFootClipModel[4]{};
    bool m_enemyFootClipModelValid[4]{};
    float m_enemyTurnStepDistance = 0.42f;

    //! 尾回転の跳びで体を持ち上げる高さ(ワールドの長さ。接地の高さに足す)
    float m_enemyHopOffsetY = 0.0f;
    void MeasureEnemyFootSlide(float deltaSeconds);

    //!@}

    //  首と尾の二次的な動きを求めて構えに足す。毎更新1回だけ呼ぶ(ばねの状態を進めるため)
    void AddEnemySecondaryMotion(Combat::EnemyTellPose& tell, float deltaSeconds);

    //  クリップのキーの数(一番多いチャンネル)
    static unsigned int EnemyClipKeyCount(const aiAnimation* clip);

    //! 足の骨(指の付け根)が足の裏からどれだけ上にあるか(モデルの長さ)。待機の最初のコマで測る
    //! 0 なら足で立たせず、従来どおり一番低い頂点を床に合わせる
    float m_enemyFootClearance = 0.0f;

    //! 待機の最初のコマ(4本の足が地面に着いた立ち姿勢)を床に置く描画の持ち上げ量(ワールドの長さ)
    //! 尾回転の専用モーションは、地面に着いた足をこの立ち姿勢の足の高さに置いて作ってあるので、この値で描く
    float m_enemyStandingGroundOffsetY = 0.0f;
    bool m_enemyStandingGroundOffsetValid = false;

    //! 走りの間、体をクリップの高さより下へ引き下ろさない効き目(0〜1。走りのクリップに入ると0.2秒で1)
    float m_enemyRunGroundWeight = 0.0f;

    //! 足で立たせたときに、床へ入るのを許す深さ(ワールドの長さ)。歩きで爪の先が約3〜5入る(記録で確認)
    static constexpr float ENEMY_MAX_GROUND_SINK = 4.0f;

    //! 足で立たせたときに、床より下へ入った頂点の深さ(ワールドの長さ。撮影の記録用)
    float m_enemyGroundSink = 0.0f;

    //! そのとき一番低かった頂点の骨(床へ入った部位。撮影の記録用)
    std::string m_enemyGroundSinkBone;
    void MeasureEnemyFootClearance();
    aiAnimation* EnemyAttackAnimationFor(Combat::EnemyAttackKind kind) const;
    const EnemyAttackClipBinding* EnemyAttackBindingFor(Combat::EnemyAttackKind kind) const;
    bool GetEnemyBoneWorld(EnemyBone role, Vector3& out) const;

    //  敵の骨のローカル座標で指定した点の、描画している姿勢でのワールド座標を求める
    //! @param  [in]  bone  骨の名前
    //! @param  [in]  local その骨のローカル座標
    //! @param  [out] out   ワールド座標。失敗したときは変えない
    //! @retval true  求められた
    //! @retval false モデルか骨が無い
    bool GetEnemyBoneLocalPointWorld(const std::string& bone, const Vector3& local, Vector3& out) const;

    //  敵の尾の骨の位置と尾の先を、根元から先へ並べて求める
    //! @param  [out] points ワールド座標の一覧。最後の要素が尾の先で、成功したときは4点以上
    //! @retval true  求められた
    //! @retval false 尾の骨が足りない
    bool GetEnemyTailPoints(std::vector<Vector3>& points) const;
    bool GetEnemyStrikeSegment(EnemyStrikePart part, Vector3& root, Vector3& tip) const;

    //  叩き付け・噛みつき・薙ぎ払いで、いま振っている部位を返す
    //! @param  [in] binding 攻撃の種類の専用クリップ。nullptr なら共通の攻撃クリップで頭を振り下ろす
    //! @return 専用クリップで振る部位。叩き付けの2連で左右反転している間は左前脚の爪
    EnemyStrikePart GetEnemyAttackStrikePart(const EnemyAttackClipBinding* binding) const;

    //--------------------------------------------------------------
    //! @name 部位ごとの当たり判定
    //! @detail 骨の位置から毎フレーム作ります。形の定義は CombatHitShapes にあります。
    //--------------------------------------------------------------
    //!@{

    //  敵の受ける形(頭・首・胴・尾・脚・翼)。プレイヤーの剣が当たるかはこれで見る
    Combat::HitShapeList BuildEnemyHurtShapes() const;

    //  受ける形がモデルの実際の太さに合っているかを測り、部位ごとの表(文字列)にする
    //  今の姿勢でスキニングした頂点を一番近いカプセルの芯へ割り当て、芯からの距離と、両端からのはみ出しを見る
    std::string MeasureEnemyHurtShapeFit() const;

    //  敵の今の攻撃で振っている部位(爪・頭・尾、突進なら体)。前のフレームからの先端の通り道も足す
    //  先端の位置を覚えるので、毎フレーム1回だけ呼ぶ
    Combat::HitShapeList BuildEnemyAttackShapes();

    //  プレイヤーの受ける形(頭・胴・腕・脚)。骨が取れなければ体を包む箱から縦長のカプセルを1つ作る
    Combat::HitShapeList BuildPlayerHurtShapes(const GM31::GE::Collision::BoundingBoxOBB& playerObb) const;

    //! プレイヤーの骨の名前(モデルの表の canonicalAliases から、読み込んだモデルにある名前を選んだもの)
    std::array<std::string, static_cast<size_t>(CanonicalJoint::Count)> m_playerJointBones;
    void ResolvePlayerJointBones();

    //! 攻撃する部位の先端の前のフレームの位置(EnemyStrikePart の並び)。速く振ったときのすり抜けを防ぐ
    std::array<Vector3, static_cast<size_t>(EnemyStrikePart::Count)> m_enemyStrikePreviousTip{};
    std::array<bool, static_cast<size_t>(EnemyStrikePart::Count)> m_enemyStrikePreviousTipValid{};

    //!@}
    //--------------------------------------------------------------
    //! @name 叩き付けの2連の左右反転
    //--------------------------------------------------------------
    //!@{

    //! 叩き付けの2連の2発目で、右前脚のクリップの姿勢を左右反転して左前脚で振っている間 true
    //! true の間は、当たり判定と軌跡を左前脚の爪から作る
    bool m_enemyComboMirrored = false;

    //! 左右反転へ切り替えた瞬間の、反転前の骨のローカル行列。右前脚を振り下ろした後の姿勢から短くつなぐために残す
    std::unordered_map<std::string, Matrix4x4> m_enemyComboBlendFromPose;

    float m_enemyComboBlendTime = 0.0f;    //!< 左右反転へ切り替えてからの時間（秒）

    //! 左右反転へ切り替えるときのつなぎの長さ（秒）
    //! 左前脚を振り上げて見せる長さ Combat::Tuning::ENEMY_SLAM_COMBO_SECOND_WINDUP より短くし、振り上げの途中で反転後の姿勢にする
    static constexpr float ENEMY_COMBO_MIRROR_BLEND_SECONDS = 0.15f;

    //!@}

    int m_enemyAnimationFrame = 0;

    //! 次のキーまでの進み具合(0〜1)。経過時間で進める(fpsに依存させない)
    float m_enemyAnimationTick = 0.0f;

    //! カットシーン終了時のIdle姿勢を、戦闘開始時のWalk先頭へ短時間でつなぐ
    static constexpr float ENEMY_INTRO_BATTLE_BLEND_SECONDS = 0.18f;

    //! 登場の演出(着地と咆哮)を決定ボタンで飛ばせるようになるまでの秒数
    static constexpr float ENEMY_INTRO_SKIP_ALLOWED_AFTER = 0.30f;

    //! 登場の咆哮の声が鳴り始めてから終わるまでの秒数
    static constexpr float ENEMY_INTRO_ROAR_SOUND_SECONDS = 3.08f;

    //! 登場の咆哮の声が鳴り始めてから、カットシーンを終えてプレイヤーへ操作を返すまでの秒数
    //! 吠え終わってから操作を返すと、動けるようになった瞬間に竜が向かってきて唐突だと言われたため、
    //! 首を持ち上げて吠え始めたところで操作を返し、残りの咆哮の間に構えや位置取りをできるようにする
    static constexpr float ENEMY_INTRO_CONTROL_AFTER_ROAR = 1.00f;

    //! カットシーンは終わり、プレイヤーは動けるが、竜はまだ登場の咆哮を続けている間 true
    bool m_enemyIntroRoarTail = false;
    bool m_enemyIntroBattleBlendActive = false;
    float m_enemyIntroBattleBlendTime = 0.0f;
    int m_enemyIntroBlendFromFrame = 0;
    float m_enemyIntroBlendFromFraction = 0.0f;
    int m_enemyLastSampledFrame = 0;
    float m_enemyLastSampledFraction = 0.0f;

    //! 攻撃の入り。噛みつきはクリップの途中(0.45秒)から再生するので、直前の姿勢から短くつなぐ
    static constexpr float ENEMY_ATTACK_BLEND_SECONDS = 0.14f;
    aiAnimation* m_enemyAttackBlendFromAnimation = nullptr;
    int m_enemyAttackBlendFromFrame = 0;
    float m_enemyAttackBlendFromFraction = 0.0f;
    float m_enemyAttackBlendTime = 0.0f;
    float m_enemyAttackBlendDuration = ENEMY_ATTACK_BLEND_SECONDS;
    bool m_enemyAttackBlendActive = false;

    //! 直前に当てていたクリップ。決着で倒れるクリップなどへ移るときのつなぎ元にする
    aiAnimation* m_enemyLastSampledAnimation = nullptr;

    //! つなぎ元の姿勢そのもの(つなぎを始めた瞬間に画面に出ていたクリップの姿勢)
    //! つなぎの途中で次のつなぎを始めると、つなぎ元のクリップのコマは画面の姿勢(2つが混ざったもの)と違う
    //! コマからつなぎ直すと、隙→後退→走り→周回のように続けて切り替わる所で、
    //! 後ろ足が一瞬17ほど跳ね上がる・体が5ほど上下するなど、1フレームで姿勢が飛ぶ
    std::unordered_map<std::string, SRTQ> m_enemyAttackBlendFromPose;
    bool m_enemyAttackBlendFromPoseValid = false;

    //! 直前に描いた姿勢を、そのままつなぎ元に使えるか(尾回転から抜けるときは使わない。下の処理を参照)
    bool m_enemyLastPoseUsableAsBlendFrom = false;

    //  つなぎを始めるときに、いま画面に出ている姿勢をつなぎ元として控える
    void CaptureEnemyBlendFromPose();
    enemy::MotionState m_previousEnemyMotionState = enemy::MotionState::Approach;

    //! ローカル軸表示用線分
    std::array<std::unique_ptr<Segment>,3> m_segments;

    std::unique_ptr<player> m_player;    //!< プレイヤ

    //! 闘技場の外の地面。遠くほど空の色に近づけ、飛来の場面で地面の端が見えないようにする
    ArenaOutskirts m_outskirts;
    std::vector<std::unique_ptr<wall>>  m_walls;    //!< 壁
    std::vector<std::unique_ptr<enemy>> m_enemies;    //!< 敵

    //! 見た目だけの闘技場パーツ。衝突判定はm_wallsが担当し、
    //! デバッグ編集画面とゲームプレイが同じ境界を共有する
    //! 床はマス目付き(距離感をつかみやすくするため)
    ArenaFloor m_arenaFloor;

    //! 石の城壁のモデル(16枚を1つのメッシュに焼き込んだもの)。読めなかったときだけ下の一色の箱で描く
    ArenaWallVisual m_arenaStoneWall;
    Box m_arenaWallVisual{1.0f, 1.0f, 1.0f};
    Box m_arenaWallCapVisual{1.0f, 1.0f, 1.0f};

    //! 影生成パス用のシェーダー(深度だけを書き込む)
    //! スキンあり・なしで頂点の変換が違うため2種類持つ
    CShader m_shadowDepthShader;
    CShader m_shadowDepthSkinShader;
    bool m_shadowEnabled = true;

    //! キャラクターのモーションブラー。dev_settings.ini の motion_blur=0 で切れる(見比べる撮影用)
    MotionBlur m_motionBlur;
    bool m_motionBlurEnabled = true;

    //! dev_settings.ini の lockon_at によるロックオンを済ませたか
    bool m_debugLockOnAtDone = false;

    //! 剣の軌跡。武器ボーン由来のワールド座標だけを使うため、
    //! 剣モデルやプレイヤーモデルを差し替えてもそのまま動く
    WeaponTrail m_playerWeaponTrail;

    //! 命中点の火花。当たったワールド座標と向きだけを渡すため、
    //! 敵の攻撃や別の武器にも同じものを使える
    HitEffect m_hitEffect;

    //! 敵が吐く火球。飛んでいる弾・着弾の爆発・吐く前に口に溜まる火
    EnemyFireball m_enemyFireball;

    //! 敵の口の位置(ワールド)。火球を吐く位置と、口に溜まる火の位置に使う
    //! アニメーションの更新で骨から求め直す(首を持ち上げる構えも含めた位置になる)
    Vector3 m_enemyMouthPosition{};
    bool m_enemyMouthValid = false;

    //! 口の縁の点(ワールド)。よだれの糸の端を付ける所。左右それぞれ奥から前へ並び、上あごと下あごで向かい合う
    //! 下あごの点は下あごの骨に、上あごの点は上あごの骨に付いて動く(口を開ければ上下に離れる)
    EnemyDrool::MouthPoints m_enemyLowerLip{};
    EnemyDrool::MouthPoints m_enemyUpperLip{};
    bool m_enemyLipValid = false;

    //! 口の縁の点の、それぞれの骨から見た位置。休止姿勢から1度だけ求める(0 = まだ、1 = 求めた、-1 = 求められない)
    EnemyDrool::MouthPoints m_enemyLowerLipLocal{};
    EnemyDrool::MouthPoints m_enemyUpperLipLocal{};
    int m_enemyLipLocalState = 0;

    //! 敵の体の動きに付ける演出(土煙・地面の衝撃の輪・咆哮の衝撃波)
    EnemyMotionEffects m_enemyMotionFx;

    //! 下あごの縁から垂れる、粘るよだれの糸
    EnemyDrool m_enemyDrool;

    //! 敵の攻撃の通り道。剣の軌跡と同じ WeaponTrail を、尾と頭に1本ずつ持たせる
    WeaponTrail m_enemyTailTrail;
    WeaponTrail m_enemyHeadTrail;

    //--------------------------------------------------------------
    //! 足が地面を踏んだ瞬間を見つけるための、足1本ごとの記録
    //--------------------------------------------------------------
    struct EnemyFootTracker
    {
        const char* bone = "";
        float previousHeight = 0.0f;    //!< 前のフレームの足の骨の高さ(床から)
        float liftedHeight = 0.0f;    //!< 前に踏んでから一番高く上がった高さ
        float descentSpeed = 0.0f;    //!< 下ろしている速さ(踏んだ強さに使う)
        bool valid = false;
    };
    EnemyFootTracker m_enemyFeet[4];
    enemy::MotionState m_enemyFxPreviousState = enemy::MotionState::Approach;
    float m_enemyFxPreviousStateTime = 0.0f;
    float m_enemyChargeDustTimer = 0.0f;

    //! 咆哮の衝撃波を出し続ける残り時間と、次の輪までの時間
    float m_enemyRoarFxSeconds = 0.0f;
    float m_enemyRoarRingTimer = 0.0f;
    //! 咆哮の声の圧を見せる画面の歪み (衝撃波の輪・色収差・放射状のぶれ・周辺の暗さ)
    RoarScreenDistortion m_roarDistortion;

    //! 命中の手応え用。残り時間で減衰させる
    //! 敵は被弾時に発光させ、プレイヤー被弾時は画面端を赤くする
    float m_enemyHitFlashTime = 0.0f;
    float m_playerDamageFlashTime = 0.0f;

    //! 体力バーの赤い部分の右端(今の体力 + 時間で戻る体力)。描画と撮影ログ用
    //! 赤の量・戻る速さは OneVsOneCombat が持つ(実際に体力が戻るので戦闘側の値)
    //! 調整値は CombatAttackTable.h の PLAYER_RECOVERY_*
    float m_playerHpTrail = Combat::Tuning::PLAYER_MAX_HP;

    //! 攻撃中だけカメラを寄せる。引いたままだと画面内のキャラクターが小さく、
    //! 振りの迫力が出ないため、踏み込みに合わせて距離を詰める
    float m_cameraBaseDistance = 70.0f;
    float m_cameraDistanceCurrent = 70.0f;
    float m_cameraBaseTargetHeight = 25.0f;

    //! マウスで視点を回すか(カーソルをゲーム画面に閉じ込める)。左Altで切り替える
    bool m_mouseLookCaptured = true;

    //! 戦闘中の一時停止(Esc・パッドのSTART)。止めている間は update の大半を通さない
    bool m_paused = false;

    //! 調整用: 動きをゆっくり・止めて見る(devmode のときだけ)
    //! F7 で 1 → 0.5 → 0.25 → 0.1 倍と遅くし、F8 で止める・再開、止めている間 F9 で1コマ進める
    //! カメラは遅くしない(止めている間も回り込んで見られる)
    float m_debugTimeScale = 1.0f;
    bool m_debugTimeFrozen = false;
    bool m_debugStepRequested = false;
    void DrawDebugTimeOverlay();

    //  足の接地(フットロック)。移動中、接地している足のつま先をワールドへ固定して脚をIKで合わせる
    void UpdateFootLock(float deltaSeconds);

    //  技の間、地面に着いている足が滑らないようにキャラクターの位置をずらす(技の表の anchorPlantedFoot)
    void UpdatePlantedFootAnchor();

    //  撮影・調整用: 動かない・攻撃しない・倒れない敵(練習台)をプレイヤーの正面へ置く
    void PlaceTrainingDummy();

    //  攻撃ごとのシルエット。クリップの姿勢へ、首・あご・尾・前脚の回転を重ねる
    //  構えが無いとき(攻撃していないとき)も毎フレーム呼ぶこと
    //  前のフレームで重ねた回転を取り消すのもこの中で行っている
    void ApplyEnemyTellPose(const Combat::EnemyTellPose& tell);

    //  構えから「骨の名前 → 重ねる回転」を作る。見た目の計算だけで、メッシュには触らない
    std::unordered_map<std::string, Matrix4x4> BuildEnemyTellRotations(
        const Combat::EnemyTellPose& tell) const;

    //  敵の口の位置を骨から求め直す。アニメーションの姿勢を確定した直後に呼ぶ
    void UpdateEnemyMouthPosition();

    //  火球を吐く。狙いは今のプレイヤーの足元で、敵の正面から曲げられる角度に収める
    void LaunchEnemyFireball(const enemy& source);

    //  火球を進め、着弾したら爆発・ダメージ・吹き飛ばしを出す。口に溜まる火もここで更新する
    void UpdateEnemyFireballs(float deltaSeconds, bool playerInvincible);

    //  突進が壁にぶつかった。よろめかせ、攻撃を取り消し、破片と土煙を出す(よろめきに入れたときだけ)
    void OnEnemyChargeHitWall(enemy& e, const Vector3& headPosition, const Vector3& forward);

    //  敵の体(骨の位置に置いた球の集まり)が闘技場の壁にめり込んでいたら、体ごと内側へ押し戻す
    //  アニメーションの姿勢を確定した後に呼ぶ
    //! @param  [in] deltaSeconds 前のフレームからの経過時間(秒)。戻す速さと尾を曲げる速さの上限に使う
    void PushEnemyBodyOutOfWalls(float deltaSeconds);

    //! このフレームで壁から押し戻した量(撮影のログ用)
    Vector3 m_enemyWallPush{};

    //! 尾の中ほどから先が壁に触れたとき、体を押す代わりに尾を壁から離す向きへ曲げる量(tailYaw に足すラジアン)
    float m_enemyTailWallBend = 0.0f;

    //! このフレームで尾が壁に触れていたか(触れていない間だけ、曲げをゆっくり戻す)
    bool m_enemyTailTouchingWall = false;

    //  敵の骨のワールド座標。モデルが読めていない・骨が無いときは false
    bool GetEnemyBoneWorld(const char* bone, Vector3& out) const;

    //  敵の動きに付ける演出を出す・進める。アニメーションの姿勢を確定した後に毎フレーム呼ぶ
    //  (登場演出の間も呼ぶ)
    void UpdateEnemyMotionEffects(float deltaSeconds);

    //  足が地面を踏んだ瞬間に土煙を出す
    void UpdateEnemyFootDust(float deltaSeconds);

    //  攻撃の通り道(尾・爪・あご)と、叩き付けが地面を打った瞬間の土煙
    void UpdateEnemyAttackEffects();

    //  咆哮の衝撃波を seconds 秒のあいだ出し続ける
    void StartEnemyRoarEffect(float seconds);

    //  出ている演出と攻撃の通り道を消す(リセット・タイムラインエディターを開いたとき)
    void ClearEnemyMotionEffects();
    bool m_footLockEnabled = true;
    FootLock::Settings m_footLockSettings{};
    FootLock::FootState m_footLockLeft{};
    FootLock::FootState m_footLockRight{};

    //! UpdatePlantedFootAnchor の基準の足。-1 は基準なし、0 は左、1 は右
    int m_anchorFoot = -1;

    //! 前のフレームでの左右のつま先の位置 (モデルの空間。0 は左、1 は右)
    Vector3 m_anchorToesModel[2]{};
    CAnimationMesh::LegIKChain m_leftLegChain{};
    CAnimationMesh::LegIKChain m_rightLegChain{};
    bool m_legChainsResolved = false;

    //! プレイヤーの描画用の接地。立ち姿勢の持ち上げ量と地面の高さ(前転中だけ体の最下点で合わせ直す)
    float m_playerStandingGroundOffsetY = 0.0f;

    //! 毎フレーム作り直す接地の持ち上げ量(変化の速さを制限するため、前の値を覚えておく)
    float m_playerGroundOffsetY = 0.0f;
    bool m_playerGroundOffsetReady = false;

    //! 足の骨から靴底までの距離。最初のフレームに1度だけ測る
    float m_playerSoleOffsetY = 0.0f;
    bool m_playerSoleOffsetReady = false;

    //! 足の骨から脚の付け根までの高さ (モデルの座標)。m_playerSoleOffsetY と同じフレームに測る。0 は測れなかったことを表す
    float m_playerStandingHipHeight = 0.0f;

    float m_playerGroundY = 0.0f;

    //! プレイヤーの実際の移動速度(ワールド単位/秒)。カメラの自動追従に使う
    Vector3 m_playerWorldVelocity{ 0.0f, 0.0f, 0.0f };
    OneVsOneCombat m_combat;
    int m_lastPlayerComboStep = 0;
    bool m_lastPlayerHeavyAttack = false;

    //--------------------------------------------------------------
    //! 先行入力で覚えておく操作
    //! @detail 回避中に押した攻撃や、キャンセルできない攻撃中に押した回避を少しの間覚えておき、
    //!         出せるようになった瞬間に出します(モンスターハンター・エルデンリングと同じです)。
    //!         覚えるのは最後に押した1つだけです。
    //--------------------------------------------------------------
    enum class BufferedAction { None, Attack, HeavyAttack, Dodge };
    BufferedAction m_bufferedAction = BufferedAction::None;
    float m_bufferedActionTime = 0.0f;
    static constexpr float INPUT_BUFFER_SECONDS = 0.3f;

    //! 回避中に押した攻撃の予約を、回避が終わるまで保つか(false では INPUT_BUFFER_SECONDS で予約が切れる。比較用)
    bool m_holdAttackBufferDuringDodge = true;
    bool m_resultRequested = false;

    //--------------------------------------------------------------
    //! @name 決着の演出
    //! @detail 体力が0になった瞬間にリザルトへ切り替えず、一度スローモーションにして、
    //!         倒れるところを見せてから画面を暗くしてリザルトへ移ります。
    //!         流れの間も通常の更新(アニメーション・エフェクト)を通し、時間だけを遅くします。入力と戦闘判定は止めます。
    //--------------------------------------------------------------
    //!@{

    //--------------------------------------------------------------
    //! 決着の種類
    //--------------------------------------------------------------
    enum class BattleFinish { None, Victory, Defeat };
    void BeginBattleFinish(bool victory);

    //  今のスローモーションの倍率。m_battleFinishTime(実時間)から決まる
    float BattleFinishTimeScale() const;

    //  演出の進行(咆哮・地響き・カメラ・リザルトへの移動)。実時間を渡す
    void UpdateBattleFinish(float realDeltaSeconds);
    void UpdateBattleFinishCamera(float realDeltaSeconds);

    //  倒した敵の大きさ(ワールドの長さ)。x = 体の前後の長さ、y = 高さ、z = 左右の幅(翼を含む)
    Vector3 MeasureEnemyFinishExtents(const enemy& foe) const;
    void DrawBattleFinishOverlay();
    BattleFinish m_battleFinish = BattleFinish::None;
    float m_battleFinishTime = 0.0f;    //!< 決着してからの実時間(秒)
    bool m_battleFinishRoarPlayed = false;
    bool m_battleFinishImpactDone = false;

    //! カメラ: 決着の瞬間の位置から、見せたいものを回り込む位置へつなぐ
    Vector3 m_finishCameraStartPosition{};
    Vector3 m_finishCameraStartLookat{};
    Vector3 m_finishFocusOffset{};    //!< 倒れる敵の足元の位置から注視点までのずれ
    float m_finishCameraYaw = 0.0f;

    //! 演出の間に回り込む角度(ラジアン)
    float m_finishCameraOrbitDelta = 0.0f;

    //! 討伐のカメラの距離と高さ(倒した敵の大きさから決める。BeginBattleFinish)
    float m_finishVictoryDistance = FINISH_VICTORY_CAMERA_DISTANCE;
    float m_finishVictoryHeight = 26.0f;

    //! 力尽きたときに回り込む向き(-1で上から見て反時計回り、+1で時計回り)
    float m_finishDefeatSpinSign = -1.0f;

    //! 撮影・調整用(dev_settings.ini の debug_finish)を1回だけ効かせる
    bool m_debugFinishDone = false;

    //--------------------------------------------------------------
    //! @name 難易度の調整用の自動のプレイヤー (dev_settings.ini の auto_play)
    //--------------------------------------------------------------
    //!@{

    //  自動のプレイヤーに画面の情報を渡し、このフレームに押す操作を受け取る
    AutoPlay::Action UpdateAutoPlay(float deltaSeconds);

    //  試合の結果を1行書き、決まった数の試合を終えたらゲームを閉じる
    void WriteAutoPlayResult(const char* result);

    AutoPlay::Player m_autoPlayer;
    int m_autoPlayLevel = -1;             //!< 腕前。-1 は使わない
    float m_autoPlayPreviousHp = 0.0f;    //!< 被弾を数えるための前のフレームの体力
    int m_autoPlayHitsTaken = 0;          //!< この試合で被弾した回数
    int m_autoPlayHitsByKind[6] = {};     //!< 攻撃の種類ごとの被弾の回数
    int m_autoPlayLandedByKind[6] = {};   //!< 攻撃の種類ごとの、当たった回数 (調整用の無敵で体力が減らないときも数える)
    bool m_autoPlayResultWritten = false; //!< この試合の結果を書いたか
    float m_autoPlayLowestHp = 0.0f;      //!< この試合で最も減ったときの体力
    int m_autoPlayRageCount = 0;          //!< この試合で敵が怒った回数
    bool m_autoPlayWasEnraged = false;

    //!@}

    //! 時間配分(どれも実時間の秒)。討伐は倒れるクリップ(2.5秒)を最後まで見せてから暗くする
    static constexpr float FINISH_VICTORY_FREEZE_END = 0.10f;
    static constexpr float FINISH_VICTORY_SLOW_END = 0.95f;
    static constexpr float FINISH_VICTORY_RECOVER_END = 1.35f;
    static constexpr float FINISH_VICTORY_FADE_START = 4.30f;
    static constexpr float FINISH_DEFEAT_FREEZE_END = 0.06f;
    static constexpr float FINISH_DEFEAT_SLOW_END = 0.75f;
    static constexpr float FINISH_DEFEAT_RECOVER_END = 1.05f;

    //! 力尽きたときは、倒れたハンターを画面の中央に映したまま8秒ほど見せてから暗くする
    //! (モンハンの初期作〜MHXX では約10秒映す。決定ボタンで飛ばせる)
    static constexpr float FINISH_DEFEAT_FADE_START = 8.00f;
    static constexpr float FINISH_FADE_SECONDS = 1.00f;

    //! カメラの距離と、闘技場の内側に収める半径(壁の少し手前)
    static constexpr float FINISH_VICTORY_CAMERA_DISTANCE = 115.0f;

    //! 力尽きたとき、渦を巻いて引いていくカメラの最初と最後の距離・高さ
    static constexpr float FINISH_DEFEAT_CAMERA_DISTANCE_START = 34.0f;
    static constexpr float FINISH_DEFEAT_CAMERA_DISTANCE_END = 125.0f;
    static constexpr float FINISH_DEFEAT_CAMERA_HEIGHT_START = 16.0f;
    static constexpr float FINISH_DEFEAT_CAMERA_HEIGHT_END = 85.0f;

    //! 回り込む速さ(ラジアン/秒)。8秒で約140度
    static constexpr float FINISH_DEFEAT_SPIN_SPEED = 0.30f;
    static constexpr float FINISH_CAMERA_SAFE_RADIUS = 280.0f;

    //! これより後なら決定ボタンで飛ばせる(回避を連打していて誤って飛ばさないよう、すぐには受け付けない)
    static constexpr float FINISH_SKIP_ALLOWED_AFTER = 1.50f;

    //! 倒れるクリップ(dragon_die.dae)で体が地面に着く時刻(クリップの秒)。ここで地響きを出す
    //! 撮影のログの胴の高さで測った(クリップの2.0〜2.3秒で19→9.5単位へ落ちる)
    static constexpr float ENEMY_DEATH_BODY_IMPACT_SECONDS = 2.15f;
    static constexpr float ENEMY_FINISH_BLEND_SECONDS = 0.25f;

    //!@}

    //  飛来の場面(ローディング画面)。タイトルやリザルトから来たとき、登場演出の前に流す
    //  ドラゴンが夕日を背に迫ってくる間に、裏のスレッドで読み込む。読み込みが終わると下へ降下し、
    //  雲に包まれて白くなったところで登場演出の落下へつなぐ
    void UpdateDragonFlight(float deltaSeconds);

    //  初期化の分割。init(飛来の場面に必要なもの) → LoadPlayerAssetsOnWorker(裏のスレッド) → FinishSceneInit
    //  飛来の場面を流さないときは、init の中で順に呼ぶ
    void LoadPlayerAssetsOnWorker();
    void FinishSceneInit();
    std::future<void> m_loadFuture;
    bool m_flightLoadFinished = false;

    //! 読み込みが終わった時刻(m_flightTime)。押すボタンの案内を浮かび上がらせるのに使う
    float m_flightLoadFinishedTime = 0.0f;

    //! 読み込みの後に決定ボタンが押された(降下して戦いへ入る)
    bool m_flightStartRequested = false;

    void DrawDragonFlight();

    //  飛んでいる姿勢(骨の名前 → 重ねる回転)。dive は急降下へ移る度合い(0〜1)
    std::unordered_map<std::string, Matrix4x4> BuildEnemyFlightRotations(float flapPhase, float dive) const;

    //  翼だけの回転。open は開き具合(0でふだんのたたんだ翼、1で広げて羽ばたく)
    //  飛来の場面と、続く落下の場面の両方で使う
    std::unordered_map<std::string, Matrix4x4> BuildEnemyWingRotations(float flapPhase, float open) const;

    //  雲を突き抜ける瞬間までの高さの変化。雲海がこの分だけ下から迫る
    float DragonFlightCloudRise() const;
    bool m_flightActive = false;
    float m_flightTime = 0.0f;
    float m_flightDiveTime = 0.0f;    //!< 降下が始まってからの秒。始まるまでは0
    float m_flightFlapPhase = 0.0f;

    //! 落下へ切り替わった後、白が消えるまでの残り秒
    float m_flightWhiteFade = 0.0f;

    //! 落下中の翼の開き具合。着地に向けて0へたたむ
    float m_enemyFallWingOpen = 0.0f;

    SRT m_flightDragonSrt{};
    FlightBackdrop m_flightBackdrop;
    static constexpr float FLIGHT_FADE_IN_SECONDS = 0.35f;

    //! 遠くから迫ってくる時間。これより前に決定ボタンが押されたら、降下は見せずに白まで飛ばす
    static constexpr float FLIGHT_APPROACH_SECONDS = 3.00f;

    //! 降下してから白くなり始めるまで
    static constexpr float FLIGHT_DIVE_SECONDS = 0.90f;

    static constexpr float FLIGHT_WHITE_SECONDS = 0.25f;

    //! 最初のカメラとの距離
    static constexpr float FLIGHT_CAMERA_DISTANCE_START = 1000.0f;

    //! 迫り切ったときの距離
    static constexpr float FLIGHT_CAMERA_DISTANCE_END = 125.0f;

    //! 白くなるまでに下へ抜ける距離
    static constexpr float FLIGHT_DIVE_DROP = 240.0f;

    static constexpr float FLIGHT_CLOUD_SPEED = 620.0f;
    static constexpr float FLIGHT_WING_SCALE = 2.6f;

    //! 付け根を上下させる大きさ
    static constexpr float FLIGHT_WING_FLAP = 0.55f;

    //! 先の骨を開く量
    static constexpr float FLIGHT_WING_TIP_OPEN = 0.9f;

    //! 先の骨がしなる大きさ
    static constexpr float FLIGHT_WING_TIP_FLAP = 0.35f;

    //! たたむときに付け根を上げる量
    static constexpr float FLIGHT_WING_FOLD_LIFT = 0.5f;

    static constexpr float FLIGHT_WHITE_FADE_SECONDS = 0.40f;

    bool m_enemyIntroActive = true;
    bool m_enemyRoarPlayed = false;
    bool m_lockOnTarget = false;
    float m_enemyIntroTime = 0.0f;
    Vector3 m_enemyIntroLandingPosition{ 0.0f, 0.0f, -120.0f };
    float m_playerStamina = 100.0f;
    static constexpr float PLAYER_MAX_STAMINA = 100.0f;
    int m_dodgeInvincibleStartFrame = 0;

    //! 無敵は前転0.5秒のうち0〜0.27秒。0.2秒では、予兆を見て転がっても着地際に当たることが多く、
    //! ほぼ避けられない(ダークソウルのローリングも転がりの前半が無敵)
    int m_dodgeInvincibleEndFrame = 16;

    //! ジャスト回避の後の反撃で敵を怯ませるか。切ると、前転でくぐり抜けても何も起きない。見返りの有無を遊んで見比べるための切り替え
    bool m_justDodgeCounterEnabled = true;

    //! ジャスト回避の後、反撃の攻撃を始められる秒数。前転の最中は数えず、転がり終わってから数える
    //! 前転 (0.50秒) より短くし、隙を見ずに押し続けているだけで反撃になることを避ける
    float m_justDodgeCounterSeconds = 0.40f;

    //! 反撃を始められる残りの秒数。0 なら受付していない
    float m_justDodgeCounterTimer = 0.0f;

    //! 受付の間に始めた攻撃(コンボの続きを含む)がまだ続いていて、当たれば敵を怯ませるか
    bool m_counterAttackActive = false;

    //! ジャスト回避とみなす、回避を始めてから攻撃が体に届くまでのフレーム数の上限 (60フレーム/秒)
    //! 6フレームは0.1秒。無敵 (0〜16) のうち押し始めの一部だけにして、予兆を見て早めに転がっただけでは出ないようにする
    int m_justDodgeWindowFrames = 6;

    //! 直前に前転の無敵でくぐり抜けた一撃が、回避の何フレーム目だったか(まだ無ければ -1。調整の表示用)
    int m_lastDodgeThroughFrame = -1;

    //! 直前にくぐり抜けた一撃がジャスト回避だったか(調整の表示用)
    bool m_lastDodgeThroughJust = false;

    //! ジャスト回避の合図(体が一瞬光り、反撃の受付の間は剣が光る)を出すか。合図の有無を遊んで見比べるための切り替え
    bool m_justDodgeCueEnabled = true;

    //! ジャスト回避の合図の色。体・剣・反撃の軌跡に同じ色を使い、「よけた → この剣で崩せる」をつなげて見せる
    //! 被弾の赤・剣の軌跡の金色・敵の軌跡の赤と見分けられる青にする
    //! 白に寄せると、明るい砂色の床の上で剣の光が溶けて見えなくなる
    float m_justDodgeCueColor[3] = { 0.30f, 0.62f, 1.0f };

    //! ジャスト回避が決まった瞬間に体が光る秒数
    float m_justDodgeFlashSeconds = 0.22f;

    //! 体が光る強さ。最初のコマの値で、残り時間に合わせて弱める
    float m_justDodgeFlashStrength = 0.45f;

    //! 体が光る残りの秒数
    float m_justDodgeFlashTime = 0.0f;

    //! 剣の光の太さ。刃の両側へ広げる幅の半分を、刃の長さに対する割合で表す
    float m_counterSwordGlowWidth = 0.18f;

    //! 剣の光の強さ
    float m_counterSwordGlowStrength = 1.0f;

    //! 剣の光の今の濃さ (0〜1)。受付が開くと素早く上げ、閉じたら素早く下げる。いきなり消えるとちらついて見えるため
    float m_counterSwordGlow = 0.0f;

    //! 剣が光り始めてからの秒数。脈打ちと剣先のきらめきの回転に使う
    float m_counterSwordGlowPhase = 0.0f;

    //! 反撃の受付中(前転中を含む)か、反撃の攻撃がまだ続いているか
    bool IsCounterReady() const { return m_justDodgeCounterTimer > 0.0f || m_counterAttackActive; }

    //  反撃の受付の間、剣の刃に沿って光を描く。光のにじみの準備と合成の間で呼ぶ
    void DrawCounterSwordGlow();

    //! 剣の光を描く板
    EffectBatch m_counterSwordGlowBatch;

    //! 強攻撃の振りかぶりを回避で取り消せる最後のフレーム (60 fps 基準)。弱攻撃には使わない (OneVsOneCombat::CanCancelPlayerAttack)
    int m_attackCancelEndFrame = 18;
    bool m_drawAttackCollisionDebug = false;
    bool m_drawAttackCollisionLabels = false;
    bool m_drawAttackCollisionXray = false;
    bool m_drawPlayerObb = false;
    bool m_drawEnemyObb = false;
    bool m_drawEnemyAabb = false;
    bool m_drawSwordObb = false;
    bool m_drawAttackAabb = false;

    //! 部位ごとの判定(カプセル)。剣の判定の箱と同じく、当たり判定の形を描くときに出す
    bool m_drawEnemyHurtShapes = true;
    bool m_drawPlayerHurtShapes = true;
    bool m_drawEnemyAttackShapes = true;

    //! 剣の攻撃する形。攻撃の判定が出ている間だけ描く
    bool m_drawSwordShapes = true;

    //! 「モデルとの太さを測る」の結果(デバッグ表示の当たり判定タブに出す)
    std::string m_hitFitReport;
    bool m_drawLegacyPhysicsDebug = false;

    //! 攻撃ごとの構えを見比べるための調整用(デバッグ表示からのみ操作する)
    bool m_forceEnemyAttack = false;
    int m_forcedEnemyAttackIndex = 0;

    //  撮影・調整用の連続保存。dev_settings.ini の capture_dir を指定すると、
    //  戦闘開始から capture_start 秒後から capture_interval 秒ごとに capture_count 枚、
    //  ゲームが描いた絵をPNGで保存する。capture_exit=1 なら撮り終えたらゲームを終える
    //  画面を撮るのと違ってウィンドウを前面へ出さなくてよいので、PCを使っている人の邪魔をしない
    void CaptureFrameIfRequested();

    //  撮影中は、敵の状態・位置・向きを毎フレーム capture_dir\enemy_log.csv へ書く
    //  絵だけでは「いつ向き直ったか」「どの攻撃をどの距離で選んだか」が読み取れないため
    void WriteCaptureLog();
    FILE* m_captureLog = nullptr;
    std::wstring m_captureDir;
    float m_captureStartSeconds = 0.0f;
    float m_captureIntervalSeconds = 0.1f;
    int m_captureCount = 0;
    int m_capturedFrames = 0;
    bool m_captureExit = false;

    //! capture_intro=1 のときは、戦闘ではなく登場演出(落下・着地・咆哮)の間を撮る。時刻は演出の始まりから数える
    bool m_captureIntro = false;

    //! capture_flight=1 のときは、飛来の場面を撮る。時刻は場面の始まりから数える
    bool m_captureFlight = false;

    //! capture_ui=1 のときは、体力バーなどのUIも写した絵を保存する(既定は3D描画だけ)
    bool m_captureUi = false;

    //! capture_hit_fit=1 のときは、撮るたびに受ける形とモデルの太さの比べを capture_dir\hit_fit.txt へ足す
    bool m_captureHitFit = false;

    //! 登場演出が終わってからの経過秒。撮影の開始時刻の基準にする
    float m_battleSeconds = 0.0f;

    //--------------------------------------------------------------
    //! @name 戦闘記録(比較用)
    //--------------------------------------------------------------
    //!@{

    //  dev_settings.ini の combat_log=ファイル名 で、一戦を通して「出来事」ごとに1行書く記録を開く
    //  撮影用の enemy_log.csv(毎フレーム・枚数に上限)とは別に、
    //  回避・攻撃の入力がどう扱われたか(予約・実行・期限切れ)と、
    //  敵の攻撃がどう外れたか(前転の無敵・射程外・角度外)を後から数えるために使う
    void OpenCombatLog();
    void LogCombatEvent(const char* event, const char* detail = "", float value = 0.0f, const char* note = "");

    //  敵の攻撃の始まり・判定・出し切り・立て直しを、状態の変化から書く
    void LogEnemyAttackProgress();
    FILE* m_combatLog = nullptr;
    int m_enemyAttackSeq = 0;    //!< 一戦の中で何回目の敵の攻撃か

    //! 攻撃の種類ごとの回数
    std::array<int, 6> m_enemyAttackKindCount{};

    int m_enemyAttackKindTry = 0;    //!< いまの攻撃が、その種類の何回目か
    Combat::EnemyAttackKind m_loggedEnemyAttackKind = Combat::EnemyAttackKind::Slam;
    enemy::MotionState m_loggedEnemyState = enemy::MotionState::Standby;
    bool m_loggedDodging = false;
    bool m_loggedDodgeInvincible = false;

    //!@}
    //--------------------------------------------------------------
    //! @name 回避中の攻撃入力の自動確認
    //--------------------------------------------------------------
    //!@{

    //  dev_settings.ini の input_probe=dodge_attack で、敵を動かさない状態にして
    //  「回避を押す → input_probe_offsets 秒後に攻撃を1回だけ押す」を順に試し、戦闘記録へ結果を書く
    //  回避の早い時点で押した攻撃が、回避の終わりまでに予約切れで消えるかを確かめるため
    //  input_probe_exit=1 なら試し終えたらゲームを終える
    void UpdateInputProbe(float realDeltaSeconds, bool& pressAttack, bool& pressDodge);
    bool m_inputProbeEnabled = false;
    bool m_inputProbeExit = false;
    std::vector<float> m_inputProbeOffsets;
    int m_inputProbeIndex = -1;    //!< いま試している番号。-1は開始前

    //! いまの試行を始めてからの秒(開始前は待ち時間)
    float m_inputProbeTime = 0.0f;

    bool m_inputProbeAttackSent = false;
    bool m_inputProbeDodgeSent = false;

    //! 戦闘開始から最初の試行までの秒
    static constexpr float INPUT_PROBE_START_DELAY = 1.5f;

    //! 1回の試行の長さ(攻撃が終わり、スタミナが戻るまで)
    static constexpr float INPUT_PROBE_TRIAL_SECONDS = 2.5f;

    //!@}

    //! プレイヤBS（）ローカル座標系
    GM31::GE::Collision::BoundingSphere m_localbsplayer;

    //! プレイヤBS（）ワールド座標系
    GM31::GE::Collision::BoundingSphere m_worldbsplayer;

    //! 敵BS（）ローカル座標系
    GM31::GE::Collision::BoundingSphere m_localbsenemy;

    GM31::GE::Collision::BoundingBoxAABB m_localPlayerMeshBounds{};
    GM31::GE::Collision::BoundingBoxAABB m_localEnemyMeshBounds{};
    std::vector<wall*> m_hitWallObjects;    //!< 今フレーム衝突した壁
};

REGISTER_CLASS(GameScene)
