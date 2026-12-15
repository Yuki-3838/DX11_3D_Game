"""Blender で実行し、購入した騎士のモデル(knight_rigged_3.6.blend)を FBX へ書き出す。

販売元の knight.fbx には待機(idle2)しか動きが入っておらず、他のモーション
(歩き・走り・攻撃・回避・被弾など)は .blend の中のアクションにしか無い。
このゲームは Assimp で「モデル本体」と「1クリップ1ファイル」を別々に読むので、その形で書き出す。

使い方(Blender 4.x / 5.x):
  blender --background --disable-autoexec --factory-startup "<knight_rigged_3.6.blend>" ^
          --python tools/blender_export_knight.py -- ["<出力先フォルダ>"] [--textures "<Knight.zip を展開したフォルダ>"]
  出力先を省略するとリポジトリの assets/model/Knight に書き出す。
  --textures を付けると、ゲーム用のテクスチャ(マテリアル名.png)も作る(make_game_textures)。

書き出すもの:
  - Knight.fbx         : メッシュと骨。休止姿勢(rest)で書き出す。剣は右手の骨へスキンした部品として含める。
  - anim/Knight_<名前>.fbx : アクションごとに骨だけ。リグの制御用の骨(IK など)の動きを
                          変形用の骨へベイクする(use_armature_deform_only)。
  - anim/Knight_death.fbx  : 騎士には力尽きるモーションが無いので、リポジトリの Mixamo のクリップ
                          (assets/motion/sword and shield death.fbx)を騎士の骨格へ移し替えて作る(RETARGETS)。
  - anim/Knight_ual_slash.fbx : KinemIQ から落とした glb (assets/motion/ual sword slash.glb、git に入れない)を移し替えたもの。
                          ゲームは使わず、下の slash_step の元にする。
  - anim/Knight_slash_step.fbx    : 弱1。ual_slash の脚を、待機の構えから右足を踏み込み、振った後に引いて待機へ戻る動きに作り直す(make_weak1_step)。
  - anim/Knight_combo_step.fbx    : 弱2。combo_attack の2回目の脚を、弱1で踏み込んだ構えのまま腰をひねり、振った後に右足を引いて待機へ戻る動きに作り直す(make_weak2_step)。
  - anim/Knight_combo_finish.fbx  : 弱3。combo_attack の3回目の脚を、弱2の構えから右足を踏み出し、振った後に引いて待機へ戻る動きに作り直す(make_weak3_finish)。
                          弱攻撃の3つは元のアクションを使うので、--only で絞るときは
                          ual_slash,mx_idle,slash_step,combo_step,combo_finish をまとめて入れる。

注意: 書き出した FBX は購入した有料アセットなので、公開リポジトリへコミットしない(.gitignore 済み)。
"""

import math
import os
import re
import sys

import bpy
from mathutils import Matrix, Quaternion, Vector

ARMATURE_NAME = "Armature"
SWORD_NAME = "bastard sword.002"
# 剣を持つ手首の骨(剣の骨 handr.002 の親)。移し替えたクリップで剣の向きを決めるのに使う。
WEAPON_WRIST = "wristr"

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
TEXTURE_DIR = None
positional = []
i = 0
while i < len(argv):
    if argv[i] == "--textures" and i + 1 < len(argv):
        TEXTURE_DIR = os.path.abspath(argv[i + 1])
        i += 2
        continue
    if argv[i] in ("--preview", "--only") and i + 1 < len(argv):
        i += 2  # 下で読む(確認画像の置き場 / 書き出す動きの絞り込み)
        continue
    positional.append(argv[i])
    i += 1
if positional:
    OUTPUT_DIR = os.path.abspath(positional[0])
else:
    OUTPUT_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "assets", "model", "Knight"))
ANIM_DIR = os.path.join(OUTPUT_DIR, "anim")
os.makedirs(ANIM_DIR, exist_ok=True)
REPO_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))

# Mixamo のクリップを騎士の骨格へ移し替えて、騎士のアクションとして足す(名前 → クリップのファイル)。
_MOTION_DIR = os.path.join(REPO_DIR, "assets", "motion")
RETARGETS = {
    "death": os.path.join(_MOTION_DIR, "sword and shield death.fbx"),
    # 前のモデルの技(ダッシュ攻撃と強攻撃1〜3)。騎士の元のクリップは攻撃が3本で、どれもその場で振るだけなので、
    # 踏み込み・回転のある前のモデルの技を移して使う(CombatAttackTable.h の DefaultKnightAttack)。
    "mx_attack": os.path.join(_MOTION_DIR, "sword and shield attack.fbx"),        # ダッシュ攻撃(跳んで斬り下ろす)
    "mx_slash": os.path.join(_MOTION_DIR, "sword and shield slash.fbx"),          # 強1(振りかぶって踏み込む振り下ろし)
    "mx_attack_3": os.path.join(_MOTION_DIR, "sword and shield attack (3).fbx"),  # 強2(前進しながらの回転斬り)
    "mx_slash_4": os.path.join(_MOTION_DIR, "sword and shield slash (4).fbx"),    # 強3(沈み込んで振り抜く回転斬り)
    "ual_slash": os.path.join(_MOTION_DIR, "ual sword slash.glb"),                 # 弱1(腰を落として右上から左下へ斜めに斬る。脚を作り直した下の slash_step の元)
    # 前のモデルの歩き・走り・横歩き(CharacterModelProfile.h の MakeKnightPlayerProfile)。
    # 騎士の元の歩きは腰を落としたすり足(約1.1m/秒)、走りは剣を前へ構えた小走り(約1.3m/秒)で、
    # ゲームの移動の速さ(歩き約2.4m/秒・ダッシュ約5.5m/秒)に合わせると歩きが約2.2倍速、
    # 走りが上限の4倍速で回り、足がばたついて見えた。前のモデルの移動はこの速さに合わせて選んだもの。
    "mx_walk": os.path.join(_MOTION_DIR, "sword and shield walk.fbx"),            # 前へ歩く
    "mx_run": os.path.join(_MOTION_DIR, "sword and shield run.fbx"),              # 前へ走る
    "mx_walk_2": os.path.join(_MOTION_DIR, "sword and shield walk (2).fbx"),      # 後ろへ歩く
    "mx_run_2": os.path.join(_MOTION_DIR, "sword and shield run (2).fbx"),        # 後ろへ走る
    "mx_strafe": os.path.join(_MOTION_DIR, "sword and shield strafe.fbx"),        # 右へ歩く
    "mx_strafe_2": os.path.join(_MOTION_DIR, "sword and shield strafe (2).fbx"),  # 左へ歩く
    "mx_strafe_3": os.path.join(_MOTION_DIR, "sword and shield strafe (3).fbx"),  # 左へ走る
    "mx_strafe_4": os.path.join(_MOTION_DIR, "sword and shield strafe (4).fbx"),  # 右へ走る
    # 前のモデルの待機。騎士の battle_idle は腰を深く落とした構え(腰の高さが脚の長さの0.68倍・膝126度)で、
    # 移し替えた歩き・走りと並べるとへっぴり腰に見えたので、こちらを使う。
    # idle (4) は構えたまま呼吸するだけの待機。idle・idle (2)・idle (3) と騎士の idle / idle2 は
    # 首を50〜180度振って周りを見回す動きが入っていて、戦闘中の待機に合わなかった。
    "mx_idle": os.path.join(_MOTION_DIR, "sword and shield idle (4).fbx"),
    # 回避の前転。騎士にも Sword and Shield Pack にも前転が無いので、Unity の無料アセット
    # 「RPG Character Mecanim Animation Pack FREE」(ExplosiveLLC)の Unarmed-DiveRoll-Forward1 を使う。
    # 骨が Empty の階層で入っているので、tools/blender_rpg_to_mixamo.py で Mixamo の骨の名前のアーマチュアへ
    # 焼き直したもの(その場で回る形)をここへ置く。配布元のあるアセットなのでリポジトリには入れない。
    "roll": os.path.join(REPO_DIR, "assets", "model", "Knight", "source", "rpg_dive_roll_mx.fbx"),
}
# 元のクリップの使う区間(先頭からの秒数)。前転は最初の約0.1秒が構えたままの溜め、1.13秒より後は
# 立ち上がった後の揺れなので切る(ゲームでは押した瞬間に跳び出し、移動の0.5秒に近い長さで回り切りたい)。
RETARGET_WINDOWS = {"roll": (0.10, 1.13)}
# 腰が休止姿勢より上がる分に掛ける倍率。元の前転は腰が身長の約2割も上がる大きな跳び込みで、
# 重い鎧の騎士だと宙に浮いて見えたので、少し低い跳び込みにする(下がる分はそのまま)。
# 0.4 まで下げると、着地の手前で剣が床へ0.23(騎士の身長2.16の1割)刺さった。0.6 で0.15
# (転がる間に頭・背中が床へ入る0.11と同じくらい。ゲームでは床へ入った分だけ体が持ち上がる)。
RETARGET_HIP_RISE_SCALE = {"roll": 0.6}
# --only 名前,名前 で、移し替えと書き出しをその動きだけにする(確認を速く回すため)。
ONLY = None
if "--only" in argv:
    ONLY = set(argv[argv.index("--only") + 1].split(","))
# 移し替えで休止姿勢の向きをそろえない骨(胴と頭)。Mixamo の回転の変化を騎士の休止姿勢へそのまま重ねる。
NO_ALIGN_BONES = {"pelvis", "spine", "spine1", "CHEST", "neck", "head"}
# 上体を起こすクリップと、起こす割合。Sword and Shield Pack の移動・待機は盾を構えて前かがみになる作りで
# (上体の前傾が歩き約10度・走り約34度)、騎士に当てると「へっぴり腰」に見えた。
# クリップ全体の平均の前傾のこの割合だけ、背骨(spine)から上をまとめて後ろへ起こす(揺れはそのまま残る)。
# 技は振りの軌道が変わるので起こさない。
UPRIGHT_FRACTION = 0.6
UPRIGHT_CLIPS = {"mx_walk", "mx_run", "mx_walk_2", "mx_run_2",
                 "mx_strafe", "mx_strafe_2", "mx_strafe_3", "mx_strafe_4", "mx_idle"}
# Mixamo の剣の刃の向き(剣の骨 mixamorig:Sword_joint のローカル)。
# Sword and Shield Pack の glb で Sword_joint にウェイトのある頂点の一番遠い点(剣先)から測った(T ポーズで正面 -Y を向く)。
MIXAMO_BLADE_LOCAL = Vector((-0.247, -0.062, 0.967))
# Mixamo の骨 → 騎士の骨。ここに無い騎士の骨(hip / chest1 / hipl など)は休止姿勢のまま親に付いていく。手と指は hand_pose の形にする。
MIXAMO_TO_KNIGHT = {
    "mixamorig:Hips": "pelvis",
    "mixamorig:Spine": "spine",
    "mixamorig:Spine1": "spine1",
    "mixamorig:Spine2": "CHEST",
    "mixamorig:Neck": "neck",
    "mixamorig:Head": "head",
    "mixamorig:LeftShoulder": "shoulderl",
    "mixamorig:LeftArm": "armupperl",
    "mixamorig:LeftForeArm": "armlowerl",
    # 手は手首の骨へ当てる。騎士の剣の骨(handr.002)は手首(wristr)の子で、手(handr)とは兄弟なので、
    # 手(handr)へ当てると剣が手の回転についていかず、前腕に付いたまま動いた。
    "mixamorig:LeftHand": "wristl",
    "mixamorig:RightShoulder": "shoulderr",
    "mixamorig:RightArm": "armupperr",
    "mixamorig:RightForeArm": "armlowerr",
    "mixamorig:RightHand": "wristr",
    "mixamorig:LeftUpLeg": "thighl",
    "mixamorig:LeftLeg": "calfl",
    "mixamorig:LeftFoot": "footl",
    "mixamorig:LeftToeBase": "toesL",
    "mixamorig:RightUpLeg": "thighr",
    "mixamorig:RightLeg": "calfr",
    "mixamorig:RightFoot": "footr",
    "mixamorig:RightToeBase": "toesR",
}
# Universal Animation Library のマネキン(glb、Unreal のマネキンと同じ骨の名前) → 騎士の骨。
UAL_TO_KNIGHT = {
    "pelvis": "pelvis",
    "spine_01": "spine",
    "spine_02": "spine1",
    "spine_03": "CHEST",
    "neck_01": "neck",
    "Head": "head",
    "clavicle_l": "shoulderl",
    "upperarm_l": "armupperl",
    "lowerarm_l": "armlowerl",
    "hand_l": "wristl",
    "clavicle_r": "shoulderr",
    "upperarm_r": "armupperr",
    "lowerarm_r": "armlowerr",
    "hand_r": "wristr",
    "thigh_l": "thighl",
    "calf_l": "calfl",
    "foot_l": "footl",
    "ball_l": "toesL",
    "thigh_r": "thighr",
    "calf_r": "calfr",
    "foot_r": "footr",
    "ball_r": "toesR",
}
# 元のクリップの骨格ごとの設定。読み込んだアーマチュアに hips の骨があるもので見分ける。
#   hips / neck: 腰と首の骨(腰の移動と上体の前傾を測る)
#   sword_joint: 剣の骨(あれば刃の向きを MIXAMO_BLADE_LOCAL で求める)
#   weapon_hand: 剣のメッシュが付いている手の骨(sword_joint が無いとき、そのメッシュから刃の向きを測る)
SOURCE_RIGS = [
    dict(bone_map=MIXAMO_TO_KNIGHT, hips="mixamorig:Hips", neck="mixamorig:Neck",
         sword_joint="mixamorig:Sword_joint", weapon_hand="mixamorig:RightHand"),
    dict(bone_map=UAL_TO_KNIGHT, hips="pelvis", neck="neck_01",
         sword_joint=None, weapon_hand="hand_r"),
]

# メッシュとアニメーションで骨の組み合わせを揃えるため、共通の設定にする。
COMMON = dict(
    use_selection=True,
    apply_unit_scale=True,
    apply_scale_options="FBX_SCALE_NONE",
    axis_forward="-Z",
    axis_up="Y",
    add_leaf_bones=False,
    use_armature_deform_only=True,
    primary_bone_axis="Y",
    secondary_bone_axis="X",
)


def action_fcurves(action):
    """Blender 4.4 以降の層付きアクションと、それより前の形の両方から F カーブを集める。"""
    if hasattr(action, "layers") and action.layers:
        curves = []
        for layer in action.layers:
            for strip in layer.strips:
                for bag in strip.channelbags:
                    curves.extend(bag.fcurves)
        return curves
    return list(action.fcurves)


def action_moves(action):
    for fc in action_fcurves(action):
        values = [k.co[1] for k in fc.keyframe_points]
        if values and max(values) - min(values) > 1e-4:
            return True
    return False


def clip_name(action_name):
    # .blend の中では歩きの名前の頭に "1" が付いている(1walk_back など)。外して揃える。
    name = re.sub(r"^\d+", "", action_name)
    return re.sub(r"[^A-Za-z0-9_]+", "_", name)


def select_only(objects):
    bpy.ops.object.select_all(action="DESELECT")
    for o in objects:
        o.hide_set(False)
        o.hide_viewport = False
        o.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]


scene = bpy.context.scene
armature = bpy.data.objects[ARMATURE_NAME]
sword = bpy.data.objects.get(SWORD_NAME)
meshes = [o for o in bpy.data.objects if o.type == "MESH" and o.parent == armature and o is not sword]

print("=== MATERIALS (material -> base color image)")
for mat in bpy.data.materials:
    images = []
    if mat.use_nodes and mat.node_tree:
        for node in mat.node_tree.nodes:
            if node.type == "TEX_IMAGE" and node.image:
                images.append(os.path.basename(node.image.filepath))
    print("  %-30s %s" % (mat.name, images))

# --- モデル本体(休止姿勢) ---
armature.data.pose_position = "REST"
bpy.context.view_layer.update()

# 剣は右手の骨(handr.002)の子として置かれている。骨の子のオブジェクトは FBX では骨の下の別ノードになり、
# このゲームの読み込み(スキンのメッシュだけを骨で動かす)では手に付いてこない。
# そこで休止姿勢の位置のまま、その骨へウェイト1でスキンした部品に作り替えて本体に含める。
# ゲームはメッシュ名に "sword" を含む部品を「内蔵の剣」として描画・攻撃判定に使う(CharacterModelProfile)。
sword_grip_bone = None
if sword and sword.parent_bone:
    grip_bone = sword.parent_bone
    sword_grip_bone = grip_bone
    # 休止姿勢での剣の位置を、骨の休止姿勢の行列から計算する。
    # (matrix_world は最後に評価したポーズ(待機の途中)の位置のままのことがあり、そのまま使うと
    #  剣が手から離れた場所(足の横)にスキンされた。骨の子は骨の「先端」を基準に置かれる)
    bone = armature.data.bones[grip_bone]
    world = (armature.matrix_world @ bone.matrix_local @ Matrix.Translation((0.0, bone.length, 0.0))
             @ sword.matrix_parent_inverse @ sword.matrix_basis)
    sword.parent = armature
    sword.parent_type = "OBJECT"
    sword.parent_bone = ""
    # 位置・向きは頂点へ焼き込み、オブジェクトの変換はほかの部品と同じ(アーマチュアと一致)にする。
    # 剣だけがオブジェクトに回転・移動を持っていると、ゲームの読み込みでは手から離れた場所に出た。
    sword.data = sword.data.copy()
    sword.data.transform(armature.matrix_world.inverted() @ world)
    sword.matrix_world = armature.matrix_world.copy()
    group = sword.vertex_groups.new(name=grip_bone)
    group.add(range(len(sword.data.vertices)), 1.0, "REPLACE")
    modifier = sword.modifiers.new("Armature", "ARMATURE")
    modifier.object = armature
    meshes.append(sword)
    print("SWORD skinned to bone", grip_bone)


def normalize_skin_weights(obj, deform_bones, max_influences=4):
    """変形用の骨の重みを、多い順に max_influences 本まで残して合計1にそろえる。

    このモデルは重みの合計が1未満の頂点が多い(腕・胸・マント・脚など数千頂点)。Blender は描画のときに
    合計で割り直すので崩れないが、ゲームのシェーダーは重みをそのまま掛けるため、足りない分だけ
    頂点が原点(足元)へ引き寄せられ、鎧やマントがトゲのように伸びた。
    また5本以上の骨に重みがある頂点もあり、ゲームは4本までしか持てない。
    """
    groups = {g.index: g for g in obj.vertex_groups if g.name in deform_bones}
    fixed = 0
    for v in obj.data.vertices:
        weights = [(g.group, g.weight) for g in v.groups if g.group in groups and g.weight > 0.0]
        if not weights:
            continue
        weights.sort(key=lambda item: item[1], reverse=True)
        kept = weights[:max_influences]
        total = sum(w for _, w in kept)
        if len(weights) == len(kept) and abs(total - 1.0) < 1e-4:
            continue
        fixed += 1
        for index, _ in weights[max_influences:]:
            groups[index].remove([v.index])
        for index, weight in kept:
            groups[index].add([v.index], weight / total, "REPLACE")
    return fixed


deform_bones = {b.name for b in armature.data.bones if b.use_deform}
for mesh in meshes:
    count = normalize_skin_weights(mesh, deform_bones)
    if count:
        print("WEIGHTS normalized %-16s %d vertices" % (mesh.name, count))

select_only([armature] + meshes)
bpy.ops.export_scene.fbx(
    filepath=os.path.join(OUTPUT_DIR, "Knight.fbx"),
    object_types={"ARMATURE", "MESH"},
    use_mesh_modifiers=False,  # Armature の変形を焼き込まない(スキンとして残す)
    mesh_smooth_type="FACE",
    bake_anim=False,
    path_mode="STRIP",
    **COMMON,
)
print("EXPORT Knight.fbx meshes=%d" % len(meshes))

# 移し替えたクリップの手の形。元のクリップの指の動きは使わない (Mixamo の骨の対応に指が無い) ので、
# 騎士の指は休止姿勢 (開いて伸ばした手) のままになり、待機・歩き・弱1・強攻撃で剣が手のひらに浮いて見えた。
# 騎士の元のクリップ combo_attack は剣をしっかり握っていて、剣は手の骨に固定されているので、その指の形をそのまま使う。
# 左手は何も持たないので、同じクリップの左手の握りを途中まで掛けて、力を抜いて軽く曲げた手にする。
HAND_POSE_ACTION = "combo_attack"
HAND_POSE_SECONDS = 1.20
OFF_HAND_CURL = 0.55            # 左手の曲げ具合 (0 で開いた手、1 で combo_attack と同じ握りこぶし)
_hand_pose = {}


def hand_pose():
    """手の形に使う骨のローカルの回転 (骨の名前 → クォータニオン)。手首より先の骨だけを持つ。"""
    source = bpy.data.actions.get(HAND_POSE_ACTION)
    if _hand_pose or source is None:
        return _hand_pose
    scene = bpy.context.scene
    ad = armature.animation_data or armature.animation_data_create()
    ad.use_nla = False
    armature.data.pose_position = "POSE"
    ad.action = source
    if hasattr(ad, "action_slot") and source.slots:
        ad.action_slot = source.slots[0]
    scene.frame_set(int(round(source.frame_range[0] + HAND_POSE_SECONDS * scene.render.fps / scene.render.fps_base)))
    for wrist, amount in (("wristr", 1.0), ("wristl", OFF_HAND_CURL)):
        for bone in armature.data.bones[wrist].children_recursive:
            rotation = armature.pose.bones[bone.name].matrix_basis.to_quaternion()
            _hand_pose[bone.name] = Quaternion().slerp(rotation, amount)
    return _hand_pose


def retarget_mixamo_clip(name, path):
    """Mixamo のクリップを読み込み、騎士の骨格へ移し替えたアクション name を作る。

    やり方: Mixamo の骨の「休止姿勢からの回転の変化」(ワールドの向き)を、対応する騎士の骨へ重ねる。
      騎士の骨の向き(ワールド) = (Mixamoの骨の今の向き × Mixamoの骨の休止の向きの逆) × そろえ × 騎士の骨の休止の向き
      そろえ = 騎士の骨の休止の向き(根元→先端)を、Mixamo の骨の休止の向きへ回す回転
    (Mixamo の休止姿勢は T ポーズ、騎士は腕を下げた形。そろえないと腕がその差だけ下がる)。
    どちらも正面が -Y・左が +X(読み込んで確かめた)なので、体全体の向きをそろえ直す必要はない。
    腰の位置は休止姿勢からの移動量を、腰の高さの比(騎士/Mixamo)で縮めて足す。
    """
    if not os.path.exists(path):
        print("RETARGET skip %s (not found: %s)" % (name, path))
        return None
    scene = bpy.context.scene
    hands = hand_pose()
    knight_fps = scene.render.fps / scene.render.fps_base
    saved_fps = (scene.render.fps, scene.render.fps_base)
    before = set(bpy.data.objects)
    before_actions = set(bpy.data.actions)
    if path.lower().endswith((".glb", ".gltf")):
        # glTF は時刻を秒で持ち、読み込むときに今のシーンのフレームレートでフレーム番号にする(シーンの値は変えない)。
        bpy.ops.import_scene.gltf(filepath=path)
    else:
        bpy.ops.import_scene.fbx(filepath=path)
    # FBX の読み込みはシーンのフレームレートをファイルの値(Mixamo は30fps)へ書き換える。
    # 騎士のほかのアクションは25fpsのフレーム番号で作られているので、すぐ戻す(戻さないと全クリップが速くなる)。
    source_fps = scene.render.fps / scene.render.fps_base
    scene.render.fps, scene.render.fps_base = saved_fps
    imported = [o for o in bpy.data.objects if o not in before]
    source = next(o for o in imported if o.type == "ARMATURE")
    rig = next(r for r in SOURCE_RIGS if r["hips"] in source.data.bones)
    source_action = source.animation_data.action
    src_start = source_action.frame_range[0]
    src_end = source_action.frame_range[1]
    if name in RETARGET_WINDOWS:
        window_start, window_end = RETARGET_WINDOWS[name]
        clip_start = src_start
        src_start = clip_start + window_start * source_fps
        src_end = min(src_end, clip_start + window_end * source_fps)
    # クリップの秒数を保つよう、騎士のフレーム(25fps)ごとに元のクリップの同じ時刻を取り出す。
    frame_start = 1
    frame_end = 1 + int((src_end - src_start) * knight_fps / source_fps + 1e-4)

    target = armature
    target.data.pose_position = "POSE"
    action = bpy.data.actions.new(name)
    action.use_fake_user = True
    target_ad = target.animation_data or target.animation_data_create()
    target_ad.use_nla = False
    target_ad.action = action

    knight_to_mixamo = {k: m for m, k in rig["bone_map"].items()}
    # 親から順に並べる(子の位置は親の姿勢から決まるため)。
    ordered = []
    def walk(bone):
        ordered.append(bone)
        for child in bone.children:
            walk(child)
    walk(target.data.bones["pelvis"])

    src_world = source.matrix_world
    src_hips = source.data.bones[rig["hips"]]
    src_hips_rest = src_world @ src_hips.head_local
    knight_pelvis_rest = target.matrix_world @ target.data.bones["pelvis"].head_local
    height_ratio = knight_pelvis_rest.z / max(src_hips_rest.z, 1e-4)
    target_world_inv = target.matrix_world.inverted()

    # 上体を起こす回転(ワールド)。正面が -Y・上が +Z なので、左右の軸(X)まわりに回す。
    upright = Quaternion()
    upright_bones = set()
    if name in UPRIGHT_CLIPS:
        leans = []
        for frame in range(frame_start, frame_end + 1):
            source_frame = src_start + (frame - frame_start) * source_fps / knight_fps
            scene.frame_set(int(source_frame), subframe=source_frame - int(source_frame))
            torso = (src_world @ source.pose.bones[rig["neck"]].head) - (src_world @ source.pose.bones[rig["hips"]].head)
            leans.append(math.atan2(-torso.y, torso.z))  # 前へ倒れているほど正
        mean_lean = sum(leans) / len(leans)
        # X 軸まわりの正の回転は上(+Z)を前(-Y)へ倒すので、起こすには負の向きへ回す。
        upright = Quaternion(Vector((1.0, 0.0, 0.0)), -UPRIGHT_FRACTION * mean_lean)
        def collect(bone):
            upright_bones.add(bone.name)
            for child in bone.children:
                collect(child)
        collect(target.data.bones["spine"])
        print("RETARGET %s upright: mean torso lean %.1f deg -> raise %.1f deg" % (
            name, math.degrees(mean_lean), math.degrees(UPRIGHT_FRACTION * mean_lean)))

    def compute_pose(frame, wrist_twist):
        """騎士のフレーム frame の姿勢(骨の名前 → アーマチュア空間の行列)。剣を持つ手首へ wrist_twist だけひねりを足す。"""
        source_frame = src_start + (frame - frame_start) * source_fps / knight_fps
        scene.frame_set(int(source_frame), subframe=source_frame - int(source_frame))
        pose = {}
        for bone in ordered:
            rest = bone.matrix_local
            if bone.parent is not None and bone.parent.name in pose:
                parent_pose = pose[bone.parent.name]
                follow = parent_pose @ (bone.parent.matrix_local.inverted() @ rest)
            else:
                follow = rest.copy()
            source_name = knight_to_mixamo.get(bone.name)
            if source_name is None:
                pose[bone.name] = follow
                continue
            sp = source.pose.bones[source_name]
            now_rot = (src_world @ sp.matrix).to_quaternion()
            rest_rot = (src_world @ sp.bone.matrix_local).to_quaternion()
            delta = now_rot @ rest_rot.inverted()
            knight_rest_rot = (target.matrix_world @ rest).to_quaternion()
            # 休止姿勢の骨の向き(根元→先端)の違いを先にそろえる。Mixamo は T ポーズ、騎士は腕を下げた形なので、
            # そろえないと腕が十数度下がったまま動き、仰向けに倒れたときに腕が床へめり込んで体ごと浮いた。
            # 胴と頭はそろえない(NO_ALIGN_BONES)。騎士の背骨は腰で約10度後ろへ反り、胸から上で前へ戻る S 字で、
            # Mixamo の向きへそろえると反りが消えて上体が約7度前へ倒れ、へっぴり腰に見えた。
            if bone.name in NO_ALIGN_BONES:
                align = Quaternion()
            else:
                src_dir = (rest_rot.to_matrix() @ Vector((0.0, 1.0, 0.0))).normalized()
                knight_dir = (knight_rest_rot.to_matrix() @ Vector((0.0, 1.0, 0.0))).normalized()
                align = knight_dir.rotation_difference(src_dir)
            world_rot = delta @ align @ knight_rest_rot
            if bone.name in upright_bones:
                world_rot = upright @ world_rot
            arm_rot = (target_world_inv.to_quaternion() @ world_rot).to_matrix().to_4x4()
            if bone.name == "pelvis":
                moved = (src_world @ sp.head) - src_hips_rest
                if moved.z > 0.0:
                    moved.z *= RETARGET_HIP_RISE_SCALE.get(name, 1.0)
                head = target_world_inv @ (knight_pelvis_rest + moved * height_ratio)
            else:
                head = follow.translation
            pose[bone.name] = Matrix.Translation(head) @ arm_rot
            if bone.name == WEAPON_WRIST and wrist_twist:
                # 骨の軸(根元→先端)まわりにひねる。
                pose[bone.name] = pose[bone.name] @ Matrix.Rotation(wrist_twist, 4, "Y")
        return pose

    # --- 剣を持つ手首のひねりを決める ---
    # Mixamo の手と騎士の手は握り方(手の中で剣がどちらを向くか)が違い、そのまま移すと
    # 倒れたときに剣が床や体へ突き刺さった。手首を骨の軸まわりに 10 度刻みで回してみて、
    # クリップ全体で剣が床・胴へめり込む量が一番少ない角度を使う。
    blade_local = []
    if sword is not None and WEAPON_WRIST in target.data.bones:
        wrist_rest_inv = target.data.bones[WEAPON_WRIST].matrix_local.inverted()
        grip_head = target.data.bones[sword_grip_bone].head_local if sword_grip_bone else None
        points = [target.matrix_world.inverted() @ (sword.matrix_world @ v.co) for v in sword.data.vertices]
        if grip_head is not None and points:
            grip = min(points, key=lambda p: (p - grip_head).length)
            tip = max(points, key=lambda p: (p - grip).length)
            blade_local = [wrist_rest_inv @ (grip + (tip - grip) * s) for s in (0.35, 0.6, 0.8, 1.0)]

    def penetration(poses, twist):
        total = 0.0
        twist_matrix = Matrix.Rotation(twist, 4, "Y")
        for pose in poses:
            wrist = pose[WEAPON_WRIST] @ twist_matrix
            base = pose["pelvis"].translation
            top = pose["head"].translation
            axis = top - base
            for local in blade_local:
                point = wrist @ local
                total += max(0.0, 0.02 - point.z)  # 床(高さ0)より下
                t = max(0.0, min(1.0, (point - base).dot(axis) / max(axis.length_squared, 1e-6)))
                total += max(0.0, 0.22 - (point - (base + axis * t)).length)  # 胴(腰→頭の太さ0.22)の中
        return total

    def misalignment(poses, blade_dirs, twist):
        """騎士の剣の向きと、元のクリップの剣の向きのずれ(1 - 内積)の合計。"""
        if not blade_dirs:
            return 0.0
        twist_matrix = Matrix.Rotation(twist, 4, "Y")
        knight_blade = (blade_local[-1] - blade_local[0]).normalized()
        total = 0.0
        for pose, source_dir in zip(poses, blade_dirs):
            direction = ((pose[WEAPON_WRIST] @ twist_matrix).to_3x3() @ knight_blade).normalized()
            total += 1.0 - direction.dot(source_dir)
        return total

    best_twist = 0.0
    if blade_local:
        untwisted = []
        blade_dirs = []
        sword_joint = source.pose.bones.get(rig["sword_joint"]) if rig["sword_joint"] else None
        blade_bone, blade_in_bone = None, None
        if sword_joint is not None:
            blade_bone, blade_in_bone = sword_joint, MIXAMO_BLADE_LOCAL
        else:
            # 剣の骨が無い骨格(glb)は、手の骨に付いた剣のメッシュの、手から一番遠い点を剣先として、刃の向きを手の骨から見た向きで持つ。
            hand = source.pose.bones.get(rig["weapon_hand"])
            holders = [o for o in imported if o.parent == source and o.parent_bone == rig["weapon_hand"]]
            blade_meshes = [o for o in imported if o.type == "MESH" and any(
                p in holders for p in (o, o.parent, o.parent.parent if o.parent else None))]
            if hand is not None and blade_meshes:
                scene.frame_set(int(src_start))
                depsgraph = bpy.context.evaluated_depsgraph_get()
                hand_world = src_world @ hand.matrix
                grip = hand_world.translation
                points = []
                for mesh in blade_meshes:
                    evaluated = mesh.evaluated_get(depsgraph)
                    points.extend(evaluated.matrix_world @ v.co for v in evaluated.data.vertices)
                tip = max(points, key=lambda p: (p - grip).length)
                blade_bone = hand
                blade_in_bone = (hand_world.to_quaternion().inverted() @ (tip - grip)).normalized()
                print("RETARGET %s blade from %d meshes on %s" % (name, len(blade_meshes), rig["weapon_hand"]))
        for frame in range(frame_start, frame_end + 1):
            untwisted.append(compute_pose(frame, 0.0))
            if blade_bone is not None:
                rotation = (src_world @ blade_bone.matrix).to_quaternion()
                # 上体を起こしたクリップでは、剣も同じだけ起きた向きを目標にする。
                blade_dirs.append((target_world_inv.to_quaternion() @ upright @ rotation @ blade_in_bone).normalized())
        candidates = [math.radians(degrees) for degrees in range(0, 360, 10)]
        # 剣の向きを元のクリップにそろえるのを優先し(振りの軌道が変わらないように)、めり込みを減らすのも見る。
        scores = {twist: misalignment(untwisted, blade_dirs, twist) + 0.5 * penetration(untwisted, twist)
                  + 0.001 * min(twist, 2 * math.pi - twist) for twist in candidates}
        best_twist = min(scores, key=scores.get)
        frames_count = max(len(untwisted), 1)
        print("RETARGET %s wrist twist %d deg (blade misalignment avg %.3f -> %.3f, penetration %.3f -> %.3f)" % (
            name, round(math.degrees(best_twist)),
            misalignment(untwisted, blade_dirs, 0.0) / frames_count, misalignment(untwisted, blade_dirs, best_twist) / frames_count,
            penetration(untwisted, 0.0), penetration(untwisted, best_twist)))

    for frame in range(frame_start, frame_end + 1):
        pose = compute_pose(frame, best_twist)
        # 計算した姿勢を、骨ごとのローカルの値(親と休止姿勢から見た値)にしてキーを打つ。
        for bone in ordered:
            pb = target.pose.bones[bone.name]
            if bone.parent is not None and bone.parent.name in pose:
                base = pose[bone.parent.name] @ (bone.parent.matrix_local.inverted() @ bone.matrix_local)
            else:
                base = bone.matrix_local
            local = base.inverted() @ pose[bone.name]
            if bone.name == "pelvis":
                pb.location = local.translation
                pb.keyframe_insert("location", frame=frame, group=bone.name)
            else:
                pb.location = (0.0, 0.0, 0.0)
                # 位置のキーが無いと、前に評価した別のクリップの位置が残り、まとめて書き出したときに上半身が約1cmずれた
                if frame == frame_start:
                    pb.keyframe_insert("location", frame=frame, group=bone.name)
            rotation = hands.get(bone.name) or local.to_quaternion()
            if pb.rotation_mode == "QUATERNION":
                pb.rotation_quaternion = rotation
                pb.keyframe_insert("rotation_quaternion", frame=frame, group=bone.name)
            elif pb.rotation_mode == "AXIS_ANGLE":
                axis, angle = rotation.to_axis_angle()
                pb.rotation_axis_angle = (angle, axis.x, axis.y, axis.z)
                pb.keyframe_insert("rotation_axis_angle", frame=frame, group=bone.name)
            else:
                pb.rotation_euler = rotation.to_euler(pb.rotation_mode)
                pb.keyframe_insert("rotation_euler", frame=frame, group=bone.name)

    for obj in imported:
        bpy.data.objects.remove(obj, do_unlink=True)
    for leftover in set(bpy.data.actions) - before_actions:
        if leftover is not action:
            bpy.data.actions.remove(leftover)
    print("RETARGET %s <- %s frames %d-%d (source %.0ffps %g-%g) height_ratio=%.3f" % (
        name, os.path.basename(path), frame_start, frame_end, source_fps, src_start, src_end, height_ratio))
    return action


def report_retarget(action, preview_dir):
    """移し替えたアクションの確認用。最後のフレームで部品ごとの一番低い点を出し、横から描いた画像を置く。"""
    scene = bpy.context.scene
    ad = armature.animation_data
    ad.action = action
    if hasattr(ad, "action_slot") and action.slots:
        ad.action_slot = action.slots[0]
    last = int(action.frame_range[1])
    scene.frame_set(last)
    depsgraph = bpy.context.evaluated_depsgraph_get()
    lows = []
    for mesh in meshes:
        evaluated = mesh.evaluated_get(depsgraph)
        data = evaluated.to_mesh()
        low = min((evaluated.matrix_world @ v.co).z for v in data.vertices)
        evaluated.to_mesh_clear()
        lows.append((low, mesh.name))
    lows.sort()
    print("CHECK %s frame %d lowest parts: %s" % (action.name, last,
          ", ".join("%s=%.3f" % (name, low) for low, name in lows[:6])))
    if not preview_dir:
        return
    os.makedirs(preview_dir, exist_ok=True)
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.color_type = "MATERIAL"
    scene.render.resolution_x = 640
    scene.render.resolution_y = 400
    camera = bpy.data.objects.new("preview_camera", bpy.data.cameras.new("preview_camera"))
    scene.collection.objects.link(camera)
    scene.camera = camera
    for frame in sorted({1 + round((last - 1) * k / 7) for k in range(8)}):
        scene.frame_set(frame)
        for view, location in (("side", Vector((-7.0, -1.0, 1.4))), ("front", Vector((0.5, -7.0, 1.4)))):
            camera.location = location
            camera.rotation_euler = (Vector((0.0, 0.0, 0.9)) - location).to_track_quat("-Z", "Y").to_euler()
            scene.render.filepath = os.path.join(preview_dir, "%s_%02d_%s.png" % (action.name, frame, view))
            bpy.ops.render.render(write_still=True)
    bpy.data.objects.remove(camera, do_unlink=True)


PREVIEW_DIR = None
if "--preview" in argv:
    PREVIEW_DIR = os.path.abspath(argv[argv.index("--preview") + 1])
for retarget_name, retarget_path in RETARGETS.items():
    if ONLY is not None and retarget_name not in ONLY:
        continue
    retargeted = retarget_mixamo_clip(retarget_name, retarget_path)
    if retargeted is not None:
        report_retarget(retargeted, PREVIEW_DIR)


# --- 弱攻撃の脚の作り直し (弱1 slash_step・弱2 combo_step・弱3 combo_finish) ---
# ゲームは技から技へ、また技から待機へ移るとき、脚の骨の回転 (腰から見た向き) を前の姿勢から混ぜていく。
# 前後の構え (どちらの足が前か、足の幅) が違うと、足を持ち上げないまま床の上で滑らせて構えを移すことになる。
# 弱攻撃は3つの別のクリップをつないでいて、そのままでは次の3か所で足が床を約1m滑った。
#   待機 (左足が前) → 弱1 (右足を前へ大きく踏み込む)
#   弱1 → 弱2 (combo_attack の2回目は左足が前の構えで始まる)
#   弱3の終わり → 待機 (combo_attack の3回目は右足を前へ踏み出したまま途中で切っている)
# そこで、上半身は元のクリップのまま、脚だけを「片足を床に着いたまま、もう片足を浮かせて踏みかえる」動きに作り直す。
# 足首の位置を決めて太ももとすねを2本の骨の IK で合わせ、着いている足はつま先の付け根を床に置いたまま向きを変える。
# 腰の位置は足に合わせて運び、ゲームは腰の前後左右の動きを踏み込みとして体に足す (技の表の rootMotionScale・anchorPlantedFoot)。
LEGS = {
    # 側: (腰の骨, 太もも, すね, 足, つま先)
    "L": ("hipl", "thighl", "calfl", "footl", "toesL"),
    "R": ("hipr", "thighr", "calfr", "footr", "toesR"),
}
IDLE_ACTION = "mx_idle"         # 待機 (CharacterModelProfile の idleClip と同じクリップ)
CARRY_DELAY = 0.12              # 踏みかえの長さのうち、浮かせ始めと下ろし終わりに足を運ばない割合
_leg_ordered = []
_leg_reach = [0.0]


def _leg_bones():
    if not _leg_ordered:
        def walk(bone):
            _leg_ordered.append(bone)
            for child in bone.children:
                walk(child)
        walk(armature.data.bones["pelvis"])
    return _leg_ordered


def leg_sample(action, seconds):
    """アクションの、クリップの秒 seconds の姿勢 (骨の名前 → アーマチュア空間の行列)。"""
    scene = bpy.context.scene
    ad = armature.animation_data or armature.animation_data_create()
    ad.use_nla = False
    armature.data.pose_position = "POSE"
    ad.action = action
    if hasattr(ad, "action_slot") and action.slots:
        ad.action_slot = action.slots[0]
    frame = action.frame_range[0] + seconds * scene.render.fps / scene.render.fps_base
    scene.frame_set(int(frame), subframe=frame - int(frame))
    return {b.name: armature.pose.bones[b.name].matrix.copy() for b in _leg_bones()}


def _shifted(matrix, offset):
    moved = matrix.copy()
    moved.translation = matrix.translation + offset
    return moved


def _smooth(x):
    x = max(0.0, min(1.0, x))
    return x * x * (3.0 - 2.0 * x)


def _quat(pose, bone):
    return pose[bone].to_quaternion()


def _child_offset(parent, child):
    """親の骨から見た子の骨の根元の位置 (休止姿勢)。"""
    bones = armature.data.bones
    return (bones[parent].matrix_local.inverted() @ bones[child].matrix_local).translation


def _frame_of(direction, pole):
    """骨の向き (Y 軸) と膝の向きから作る正規直交の基底。"""
    y = direction.normalized()
    z = (pole - y * pole.dot(y)).normalized()
    x = y.cross(z)
    return Matrix((x, y, z)).transposed()


def _knee_pole(pose, leg):
    _, thigh, calf, foot, _ = leg
    h, k, a = pose[thigh].translation, pose[calf].translation, pose[foot].translation
    axis = (a - h).normalized()
    return (k - h) - axis * (k - h).dot(axis)


def carried(x, lift, delay=CARRY_DELAY):
    """踏みかえの進み x (0-1) から、足を運ぶ割合と持ち上げる高さを返す。
    足は先に浮かせてから運び、運び終えてから下ろす。持ち上げと移動を同時に始めると、浮き始めのつま先が床をこすった。
    delay は運ばない割合。大きく踏みかえるときは小さくして、足を運ぶ時間を長く取る (運ぶ速さを抑える)。"""
    if x <= 0.0:
        return 0.0, Vector()
    if x >= 1.0:
        return 1.0, Vector()
    arc = Vector((0.0, 0.0, lift * math.sin(math.pi * x)))
    t = max(0.0, min(1.0, (x - delay) / (1.0 - 2.0 * delay)))
    # 等速に近づけて、途中の一番速いところを抑える (_smooth だけでは平均の1.5倍、半分混ぜると1.25倍)
    return 0.5 * (t + _smooth(t)), arc


def place_pelvis(pose, base, position, rotation):
    """腰を position・rotation へ置き、左右の腰の骨と太ももの根元を腰に付いていかせる。
    腰から上 (hip から上) は pose のまま残し、キーを打つときに腰との差を hip の回転で打ち消すので、上半身の振りは変わらない。"""
    pose["pelvis"] = Matrix.Translation(position) @ rotation.to_matrix().to_4x4()
    for leg in LEGS.values():
        hip_name, thigh = leg[0], leg[1]
        pose[hip_name] = pose["pelvis"] @ (base["pelvis"].inverted() @ base[hip_name])
        head = pose[hip_name] @ _child_offset(hip_name, thigh)
        pose[thigh] = Matrix.Translation(head) @ pose[thigh].to_3x3().to_4x4()


def ankle_for_ball(side, ball, foot_rotation):
    """つま先の付け根を ball に置いたまま足を foot_rotation へ向けたときの足首の位置。
    着いている足の向きを足首を中心に変えると、つま先が床の上で約0.2m動いて滑ったため、人が踏みかえるときと同じくかかとを回す。"""
    _, _, _, foot, toes = LEGS[side]
    return ball - foot_rotation.to_matrix() @ _child_offset(foot, toes)


def solve_leg(pose, side, ankle, ref_a, ref_b, s, foot_rotations):
    """脚の足首を ankle へ届かせる (2本の骨の IK)。骨のねじれと膝の曲がる向きは ref_a と ref_b を s で混ぜたものを基準にする。
    foot_rotations は足とつま先の向き (アーマチュア空間の回転)。"""
    leg = LEGS[side]
    _, thigh, calf, foot, toes = leg
    ref_thigh = _quat(ref_a, thigh).slerp(_quat(ref_b, thigh), s)
    ref_calf = _quat(ref_a, calf).slerp(_quat(ref_b, calf), s)
    pole = _knee_pole(ref_a, leg).normalized().lerp(_knee_pole(ref_b, leg).normalized(), s)
    if pole.length < 0.5:
        # 混ぜる2つの膝の向きがほぼ逆向きで、混ぜると向きが定まらない。膝が反対側へ折れて、キーの間で脚が跳ねる
        print("LEGS WARNING knee direction is unstable (%.2f)" % pole.length)
    hip = pose[thigh].translation
    a = armature.data.bones[thigh].length
    b = armature.data.bones[calf].length
    to_ankle = ankle - hip
    reach = to_ankle.length
    _leg_reach[0] = max(_leg_reach[0], reach / (a + b))
    d = max(abs(a - b) + 1e-4, min(a + b - 1e-4, reach))
    along = (a * a - b * b + d * d) / (2.0 * d)
    height = math.sqrt(max(0.0, a * a - along * along))
    axis = to_ankle.normalized()
    bend = (pole - axis * pole.dot(axis)).normalized()
    knee = hip + axis * along + bend * height
    reached = knee + (ankle - knee).normalized() * b
    for bone_name, ref, head, tail in ((thigh, ref_thigh, hip, knee), (calf, ref_calf, knee, reached)):
        ref_dir = ref.to_matrix() @ Vector((0.0, 1.0, 0.0))
        turn = _frame_of(tail - head, pole) @ _frame_of(ref_dir, pole).transposed()
        pose[bone_name] = Matrix.Translation(head) @ (turn @ ref.to_matrix()).to_4x4()
    parent = calf
    for bone_name, rotation in zip((foot, toes), foot_rotations):
        head = pose[parent] @ _child_offset(parent, bone_name)
        pose[bone_name] = Matrix.Translation(head) @ rotation.to_matrix().to_4x4()
        parent = bone_name


def foot_rotations(side, pose_a, pose_b, s):
    _, _, _, foot, toes = LEGS[side]
    return (_quat(pose_a, foot).slerp(_quat(pose_b, foot), s), _quat(pose_a, toes).slerp(_quat(pose_b, toes), s))


def key_leg_clip(name, poses):
    """アーマチュア空間の姿勢の列を、骨ごとのローカルの値にしてキーを打ったアクションにする。"""
    action = bpy.data.actions.new(name)
    action.use_fake_user = True
    ad = armature.animation_data
    ad.action = action
    if hasattr(ad, "action_slot") and action.slots:
        ad.action_slot = action.slots[0]
    # 回転は前のフレームのキーと同じ向きの符号にそろえる。符号が入れ替わると、キーの間を補間した姿勢が大きく回り、
    # 弱1の戻りでは脚が1フレームだけ約0.8m跳ね上がった
    previous = {}
    for index, pose in enumerate(poses):
        frame = 1 + index
        for bone in _leg_bones():
            pb = armature.pose.bones[bone.name]
            if bone.parent is not None and bone.parent.name in pose:
                base = pose[bone.parent.name] @ (bone.parent.matrix_local.inverted() @ bone.matrix_local)
            else:
                base = bone.matrix_local
            local = base.inverted() @ pose[bone.name]
            pb.location = local.translation
            pb.keyframe_insert("location", frame=frame, group=bone.name)
            rotation = local.to_quaternion()
            if bone.name in previous and rotation.dot(previous[bone.name]) < 0.0:
                rotation.negate()
            previous[bone.name] = rotation
            pb.rotation_quaternion = rotation
            pb.keyframe_insert("rotation_quaternion", frame=frame, group=bone.name)
    return action


def report_leg_clip(name, action, frames):
    """確認用: いくつかのフレームの両足のつま先の付け根の位置 (着いている足は動かないはず)。"""
    scene = bpy.context.scene
    ad = armature.animation_data
    ad.action = action
    if hasattr(ad, "action_slot") and action.slots:
        ad.action_slot = action.slots[0]
    for frame in frames:
        scene.frame_set(frame)
        l = armature.pose.bones["toesL"].head
        r = armature.pose.bones["toesR"].head
        print("LEGS %s frame %d ballL (%.3f,%.3f,%.3f) ballR (%.3f,%.3f,%.3f)" % (name, frame, l.x, l.y, l.z, r.x, r.y, r.z))
    # 左右の足の間 (左が +X)。負になると足が交差している (右足が左足より左にある)
    gaps = []
    for frame in range(int(action.frame_range[0]), int(action.frame_range[1]) + 1):
        scene.frame_set(frame)
        pb = armature.pose.bones
        gaps.append((min(pb["footl"].head.x - pb["footr"].head.x, pb["toesL"].head.x - pb["toesR"].head.x), frame))
    print("LEGS %s narrowest side gap between the feet %.2fm at frame %d" % ((name,) + min(gaps)))
    print("LEGS %s frames 1-%d, leg reach max %.0f%% of the leg length" % (name, len(frames) and frames[-1], _leg_reach[0] * 100.0))
    _leg_reach[0] = 0.0


def turned_foot(side, pose, degrees):
    """pose の足とつま先の向きを、床の上で degrees 回したもの (正で左へ向く)。"""
    _, _, _, foot, toes = LEGS[side]
    turn = Quaternion((0.0, 0.0, 1.0), math.radians(degrees))
    return (turn @ _quat(pose, foot), turn @ _quat(pose, toes))


def turned_pose(pose, degrees):
    """pose を腰を中心に床の上で degrees 回したもの。膝の向きを足の向きに合わせて回すときの基準に使う。"""
    center = pose["pelvis"].translation
    turn = Matrix.Translation(center) @ Matrix.Rotation(math.radians(degrees), 4, "Z") @ Matrix.Translation(-center)
    return {n: turn @ m for n, m in pose.items()}


def step_back_to_idle(base, held, idle, r, right_x, lift, delay):
    """弱1・弱2を振り終えた構え held から、左足を着いたまま右足を引いて待機の構えへ戻る途中の姿勢。
    上半身は base のまま。r は腰を運ぶ割合 (0-1)、right_x は右足の踏みかえの進み (0-1)。"""
    idle_pelvis = idle["pelvis"].translation
    ball_l = held["toesL"].translation
    home = ball_l - (idle["toesL"].translation - idle_pelvis)
    home.z = idle_pelvis.z
    position = held["pelvis"].translation.lerp(home, r)
    pose = {n: _shifted(m, position - base["pelvis"].translation) for n, m in base.items()}
    place_pelvis(pose, base, position, _quat(held, "pelvis").slerp(_quat(idle, "pelvis"), r))
    left_rotations = foot_rotations("L", held, idle, r)
    solve_leg(pose, "L", ankle_for_ball("L", ball_l, left_rotations[0]), held, idle, r, left_rotations)
    carry, arc = carried(right_x, lift, delay)
    right_home = home + (idle["footr"].translation - idle_pelvis)
    solve_leg(pose, "R", held["footr"].translation.lerp(right_home, carry) + arc, held, idle, r,
              foot_rotations("R", held, idle, carry))
    return pose


# --- 弱1: 待機の構えから、左足を着いたまま右足を前へ踏み込んで斬る (ual_slash の脚を作り直したもの) ---
# ual_slash は左右の足をそろえた構えで始まるが、待機は左足が約1m前の構えで、そのままつなぐと左足が床を約1m滑った。
# 上半身は ual_slash のまま。右足は左足の横を通り越して前へ踏み込み、腰も両足の間まで前へ出て体重を乗せる。
# 腰を約0.4mしか前へ出さなかったときは、腰が両足より後ろに残ったまま沈み、踏み込まずにしゃがんだように見えた。
# 時間は振り終わりまで ual_slash と同じ (クリップの秒をそのまま使えるので、技の表の時刻は変えない)。
# 振り抜いた後は、左足を着いたまま右足を引いて待機の構えへ戻る (弱2へつながずに待機へ戻るとき)。
# 踏み込んだ構えのまま待機へ移ると、ゲームが脚の関節の角度を混ぜて構えを移すため、両足が床を滑って戻るように見えた。
WEAK1_SOURCE = "ual_slash"
WEAK1_STEP = (0.16, 0.50)       # 右足を浮かせてから着地するまで (クリップの秒)。技の始め (0.16) から浮かせ、振りの区間 0.34-0.52 の終わり近くで着地する
                                # 0.22-0.44 秒では右足首が約0.18秒で約1.7m動き、人の足の速さに見えなかった
WEAK1_LAND = 0.50               # 踏み込んだ構え (足の向き) を取る時刻
WEAK1_FORWARD = 0.82            # 腰が前へ出る距離 (m)。待機の構えでは左足が腰より約0.63m前なので、腰が左足を少し越えて両足の間へ来る
WEAK1_LEFT = -0.08              # 腰が左へ寄る距離 (m)。負で右へ寄る。左右の足のまん中に腰を置く
WEAK1_DROP = 0.15               # ual_slash の腰の沈み込みのうち使う割合。0.7 では深くしゃがんで見えた。腰の高さを弱2・弱3 (約0.86m) にそろえる
WEAK1_STANCE = 0.52             # 踏み込んだ右足首を、左足首から前へ離す距離 (m)
WEAK1_LAND_WIDTH = 0.34         # 踏み込んだ右足首を、左足首から右へ離す距離 (m)
                                # ual_slash の位置のままだと右足が左足より左へ着地して足が交差し、もつれて見えた
WEAK1_LIFT = 0.10               # 右足首を持ち上げる高さ (m)
WEAK1_CARRY_DELAY = 0.05        # 踏み込みと戻りで右足を運ばない割合 (浮いている時間のほとんどで運び、運ぶ速さを抑える)
WEAK1_RETURN = (0.62, 1.04)     # 待機の構えへ戻り始めてから戻り終えるまで (クリップの秒)。弱2へつなぐ入力を受け付け始める時刻 (振り終わり 0.52 の直後) より後
WEAK1_RETURN_RIGHT = (0.62, 1.04)   # 戻るときに右足を浮かせてから下ろすまで (クリップの秒)
WEAK1_RETURN_LIFT = 0.10        # 戻るときに右足首を持ち上げる高さ (m)
WEAK1_SOURCE_END = 1.50         # 戻りの間の上半身は、ual_slash の振り終わりの後の構え直し (0.62-1.50 秒) を速めて使う


def make_weak1_step(name):
    source = bpy.data.actions.get(WEAK1_SOURCE)
    idle_action = bpy.data.actions.get(IDLE_ACTION)
    if source is None or idle_action is None:
        print("LEGS skip %s (%s か %s がない。--only に入れる)" % (name, WEAK1_SOURCE, IDLE_ACTION))
        return None
    fps = bpy.context.scene.render.fps / bpy.context.scene.render.fps_base
    idle = leg_sample(idle_action, 0.0)
    land = leg_sample(source, WEAK1_LAND)
    first = leg_sample(source, WEAK1_STEP[0])
    idle_pelvis = idle["pelvis"].translation
    start_pelvis = first["pelvis"].translation.copy()
    start_pelvis.z = idle_pelvis.z
    end_pelvis = start_pelvis + Vector((WEAK1_LEFT, -WEAK1_FORWARD, 0.0))
    # 左足は待機の位置に着いたまま (腰から見た待機の位置を、踏み込む前の腰の位置へ置く)
    ball_l = start_pelvis + (idle["toesL"].translation - idle_pelvis)
    right_from = start_pelvis + (idle["footr"].translation - idle_pelvis)
    right_to = ankle_for_ball("L", ball_l, _quat(land, "footl")) + Vector((-WEAK1_LAND_WIDTH, -WEAK1_STANCE, 0.0))
    right_to.z = land["footr"].translation.z
    print("LEGS %s pelvis moves %.2fm forward; right ankle travels %.2fm; left ball stays %.2fm behind the pelvis at the end" % (
        name, WEAK1_FORWARD, (right_to - right_from).length, (ball_l - end_pelvis).y))
    return_speed = (WEAK1_SOURCE_END - WEAK1_RETURN[0]) / (WEAK1_RETURN[1] - WEAK1_RETURN[0])

    def swing(u):
        base = leg_sample(source, u)
        x = (u - WEAK1_STEP[0]) / (WEAK1_STEP[1] - WEAK1_STEP[0])
        s = _smooth(x)
        drop = (base["pelvis"].translation.z - first["pelvis"].translation.z) * WEAK1_DROP
        position = start_pelvis.lerp(end_pelvis, s) + Vector((0.0, 0.0, drop))
        pose = {n: _shifted(m, position - base["pelvis"].translation) for n, m in base.items()}
        place_pelvis(pose, base, position, _quat(idle, "pelvis").slerp(_quat(base, "pelvis"), s))
        left_rotations = foot_rotations("L", idle, land, s)
        solve_leg(pose, "L", ankle_for_ball("L", ball_l, left_rotations[0]), idle, base, s, left_rotations)
        carry, arc = carried(x, WEAK1_LIFT, WEAK1_CARRY_DELAY)
        solve_leg(pose, "R", right_from.lerp(right_to, carry) + arc, idle, base, s, foot_rotations("R", idle, land, carry))
        return pose

    held = swing(WEAK1_RETURN[0])
    poses = []
    for index in range(int(round(WEAK1_RETURN[1] * fps)) + 1):
        u = index / fps
        if u <= WEAK1_RETURN[0]:
            poses.append(swing(u))
            continue
        base = leg_sample(source, min(WEAK1_SOURCE_END, WEAK1_RETURN[0] + (u - WEAK1_RETURN[0]) * return_speed))
        r = _smooth((u - WEAK1_RETURN[0]) / (WEAK1_RETURN[1] - WEAK1_RETURN[0]))
        right_x = (u - WEAK1_RETURN_RIGHT[0]) / (WEAK1_RETURN_RIGHT[1] - WEAK1_RETURN_RIGHT[0])
        poses.append(step_back_to_idle(base, held, idle, r, right_x, WEAK1_RETURN_LIFT, WEAK1_CARRY_DELAY))
    action = key_leg_clip(name, poses)
    report_leg_clip(name, action, [1, 1 + int(WEAK1_STEP[0] * fps), 1 + int(math.ceil(WEAK1_STEP[1] * fps)),
                                   1 + int(round(WEAK1_RETURN[0] * fps)), len(poses)])
    return action


# --- 弱2: 弱1で踏み込んだ構えのまま、両足を着いて腰のひねりで斬り返す (combo_step) ---
# 上半身は combo_attack の2回目 (1.00-1.70 秒) のまま。combo_attack の脚は左足が前の広い構えで、弱1の終わり (右足が前) と合わない。
# 左足を前へ踏みかえてつなぐと、足の開きが狭く腰の低い構えから左足だけを持ち上げることになり、不自然に見えた。
# そこで足は踏みかえず、つま先の付け根を床に置いたまま足先を斬る向き (右) へ回し、腰を回しながら前の右足へ体重を移す。
# クリップの 0 秒が combo_attack の 1.00 秒。
STEP_FROM_ACTION = "slash_step"
STEP_FROM_SECONDS = 0.56        # 弱1の終わりの構え (踏み込んでから待機へ戻り始めるまでの、足が止まっている 0.50-0.62 秒の間。弱2は 0.57 秒ごろから始まる)
STEP_SOURCE_ACTION = "combo_attack"
STEP_SOURCE_START = 1.00        # combo_attack の2回目の構え (クリップの秒)
STEP_SECONDS = 0.38             # 腰を回し終える時刻 (クリップの秒)。弱2の振り終わりと同じ。この後の構えのまま弱3へつなぐ
STEP_HIP_TURN = 0.65            # 弱1の終わりから combo_attack の腰の向きへ回す割合。足を着いたままなので、左の腰が前へ出る所までは回さない
STEP_FOOT_TURN = {"L": -30.0, "R": -25.0}   # 腰を回すときに足先を回す角度 (度。負で右へ向く)
STEP_SHIFT = 0.10               # 前の右足へ体重を移す距離 (m)
STEP_HEIGHT = 0.86              # 斬り返した後の腰の高さ (m)。弱1の終わりとほぼ同じ
# 弱3へつながずに待機へ戻るときは、弱1と同じく左足を着いたまま右足を引く。
# 上半身は戻り始める時刻の combo_attack の姿勢で止めておく (待機の上半身へはゲームが混ぜて移す)。
STEP_RETURN = (0.62, 1.10)      # 待機の構えへ戻り始めてから戻り終えるまで (クリップの秒)。弱3へつなぐ入力を受け付け始める時刻 (振り終わり 0.38 の直後) より後
STEP_RETURN_LIFT = 0.10         # 戻るときに右足首を持ち上げる高さ (m)
STEP_CARRY_DELAY = 0.05         # 戻るときに右足を運ばない割合


def make_weak2_step(name):
    step_from = bpy.data.actions.get(STEP_FROM_ACTION)
    source = bpy.data.actions.get(STEP_SOURCE_ACTION)
    idle_action = bpy.data.actions.get(IDLE_ACTION)
    if step_from is None or source is None or idle_action is None:
        print("LEGS skip %s (%s・%s・%s のどれかがない。--only に入れる)" % (name, STEP_FROM_ACTION, STEP_SOURCE_ACTION, IDLE_ACTION))
        return None
    fps = bpy.context.scene.render.fps / bpy.context.scene.render.fps_base
    idle = leg_sample(idle_action, 0.0)
    start = leg_sample(step_from, STEP_FROM_SECONDS)
    # 始めの腰を原点の真上へ置く。ゲームは腰の最初の位置で一番大きい成分を高さの軸とみなす (CCharacterAnimator の ClipForwardDelta)。
    # 弱1で踏み込んだ位置のまま (腰が原点から約0.86m前) だと、前後を高さと取り違えて体が前後へ動かず、戻りで左足が床を約1m滑った
    origin = Vector((-start["pelvis"].translation.x, -start["pelvis"].translation.y, 0.0))
    start = {n: _shifted(m, origin) for n, m in start.items()}
    turned = {side: turned_pose(start, STEP_FOOT_TURN[side]) for side in LEGS}
    start_position = start["pelvis"].translation.copy()
    end_position = start_position + Vector((0.0, -STEP_SHIFT, 0.0))
    end_position.z = STEP_HEIGHT

    def swing(u):
        combo = leg_sample(source, STEP_SOURCE_START + u)
        s = _smooth(u / STEP_SECONDS)
        position = start_position.lerp(end_position, s)
        pose = {n: _shifted(m, position - combo["pelvis"].translation) for n, m in combo.items()}
        place_pelvis(pose, combo, position, _quat(start, "pelvis").slerp(_quat(combo, "pelvis"), s * STEP_HIP_TURN))
        for side, leg in LEGS.items():
            rotations = turned_foot(side, start, STEP_FOOT_TURN[side] * s)
            solve_leg(pose, side, ankle_for_ball(side, start[leg[4]].translation, rotations[0]), start, turned[side], s, rotations)
        return pose

    held = swing(STEP_RETURN[0])
    hold_base = leg_sample(source, STEP_SOURCE_START + STEP_RETURN[0])
    poses = []
    for index in range(int(round(STEP_RETURN[1] * fps)) + 1):
        u = index / fps
        if u <= STEP_RETURN[0]:
            poses.append(swing(u))
            continue
        x = (u - STEP_RETURN[0]) / (STEP_RETURN[1] - STEP_RETURN[0])
        poses.append(step_back_to_idle(hold_base, held, idle, _smooth(x), x, STEP_RETURN_LIFT, STEP_CARRY_DELAY))
    action = key_leg_clip(name, poses)
    report_leg_clip(name, action, [1, 1 + int(round(STEP_SECONDS * fps)), 1 + int(round(STEP_RETURN[0] * fps)), len(poses)])
    return action


# --- 弱3: 弱2の構えから右足を踏み出して斬り、右足を引いて待機の構えへ戻る (combo_finish) ---
# 上半身は combo_attack の3回目 (1.70 秒から)。combo_attack は左足が前の構えから右足を前へ出すが、弱2の終わりは右足が前の構えなので、
# 左足を着いたまま、右足を弱2の位置から振り抜いた構え (combo_attack の 2.40 秒) の位置へ踏み出す。
# combo_attack は3回目の後 (2.40-3.40 秒) に右足を後ろへ引いて元の構えへ戻るが、弱3はその途中 (2.70 秒) で切っていた。
# そこから待機へ戻ると、右足を前に出したまま体を回した構えから待機の構えへ、両足が床を約0.9m滑った。
# 振り終わりの後の戻りを速めて再生し、左足を着いたまま右足を引いて、待機と同じ構えで終える。
# クリップの 0 秒が combo_attack の 1.70 秒。戻りの部分は FINISH_SPEED 倍の速さにして、技の終わりが遅くなりすぎないようにする。
FINISH_FROM_ACTION = "combo_step"
FINISH_FROM_SECONDS = 0.44      # 弱2の終わりの構え (腰を回し終えてから待機へ戻り始めるまでの 0.38-0.62 秒の間)
FINISH_SOURCE = "combo_attack"
FINISH_START = 1.70             # 弱3の始まり (combo_attack の秒)
FINISH_STEP = (1.74, 2.22)      # 右足を踏み出してから着地するまで (combo_attack の秒)。弱3の振り (1.94-2.24 秒) の終わりで着地する
FINISH_STEP_LIFT = 0.07         # 踏み出す右足首を持ち上げる高さ (m)。約0.6mの短い踏み出しなので低く運ぶ
FINISH_JOIN = 2.14              # 腰の位置と向きを combo_attack に合わせ終える時刻 (combo_attack の秒)
FINISH_TAIL = (2.40, 3.40)      # 戻りの部分 (combo_attack の秒)。2.40 秒は振り抜いて止まったところ、3.40 秒はクリップの終わり
FINISH_SPEED = 2.0              # 戻りの部分を再生する速さ。3.0 倍では右足首が約0.2秒で約1.7m動き、人の足の速さに見えなかった
FINISH_RIGHT = (2.50, 3.20)     # 右足を浮かせてから下ろすまで (combo_attack の秒)
FINISH_LIFT = 0.10              # 戻るときに右足首を持ち上げる高さ (m)
FINISH_CARRY_DELAY = 0.05       # 右足を運ばない割合 (浮いている時間のほとんどで運び、運ぶ速さを抑える)


def make_weak3_finish(name):
    source = bpy.data.actions.get(FINISH_SOURCE)
    idle_action = bpy.data.actions.get(IDLE_ACTION)
    step_from = bpy.data.actions.get(FINISH_FROM_ACTION)
    if source is None or idle_action is None or step_from is None:
        print("LEGS skip %s (%s・%s・%s のどれかがない。--only に入れる)" % (name, FINISH_SOURCE, IDLE_ACTION, FINISH_FROM_ACTION))
        return None
    fps = bpy.context.scene.render.fps / bpy.context.scene.render.fps_base
    idle = leg_sample(idle_action, 0.0)
    settle = leg_sample(source, FINISH_TAIL[0])
    # 左足は振り抜いたときの位置に着いたまま。弱2の終わりの構えは、左足がそこへ来るように置く
    ball_l = settle["toesL"].translation.copy()
    start = leg_sample(step_from, FINISH_FROM_SECONDS)
    start_offset = ball_l - start["toesL"].translation
    start = {n: _shifted(m, start_offset) for n, m in start.items()}
    step_start = start["footr"].translation.copy()
    step_end = settle["footr"].translation.copy()
    print("LEGS %s right ankle steps %.2fm; pelvis starts %.2fm behind and %.2fm left of the settled pose" % (
        name, (step_end - step_start).length, (start["pelvis"].translation - settle["pelvis"].translation).y,
        (start["pelvis"].translation - settle["pelvis"].translation).x))
    tail_output = (FINISH_TAIL[1] - FINISH_TAIL[0]) / FINISH_SPEED
    end_u = (FINISH_TAIL[0] - FINISH_START) + tail_output
    poses = []
    for index in range(int(round(end_u * fps)) + 1):
        u = index / fps
        source_time = FINISH_START + u
        if source_time > FINISH_TAIL[0]:
            source_time = FINISH_TAIL[0] + (source_time - FINISH_TAIL[0]) * FINISH_SPEED
        base = leg_sample(source, min(source_time, FINISH_TAIL[1]))
        if source_time <= FINISH_TAIL[0]:
            s = _smooth((source_time - FINISH_START) / (FINISH_JOIN - FINISH_START))
            # combo_attack の左足は床を少し滑るので、腰は左足から見た位置で合わせる
            position = start["pelvis"].translation.lerp(
                ball_l + (base["pelvis"].translation - base["toesL"].translation), s)
            pose = {n: _shifted(m, position - base["pelvis"].translation) for n, m in base.items()}
            place_pelvis(pose, base, position, _quat(start, "pelvis").slerp(_quat(base, "pelvis"), s))
            left_rotations = foot_rotations("L", start, base, s)
            solve_leg(pose, "L", ankle_for_ball("L", ball_l, left_rotations[0]), start, base, s, left_rotations)
            carry, arc = carried((source_time - FINISH_STEP[0]) / (FINISH_STEP[1] - FINISH_STEP[0]), FINISH_STEP_LIFT)
            solve_leg(pose, "R", step_start.lerp(step_end, carry) + arc, start, settle, s, foot_rotations("R", start, settle, carry))
            poses.append(pose)
            continue
        x = (source_time - FINISH_TAIL[0]) / (FINISH_TAIL[1] - FINISH_TAIL[0])
        right_x = (source_time - FINISH_RIGHT[0]) / (FINISH_RIGHT[1] - FINISH_RIGHT[0])
        poses.append(step_back_to_idle(base, settle, idle, _smooth(x), right_x, FINISH_LIFT, FINISH_CARRY_DELAY))
    action = key_leg_clip(name, poses)
    tail_frame = 1 + int(round((FINISH_TAIL[0] - FINISH_START) * fps))
    report_leg_clip(name, action, [1, 1 + int(round((FINISH_STEP[1] - FINISH_START) * fps)), tail_frame,
                                   tail_frame + int(tail_output * fps / 2), len(poses)])
    return action


for _leg_clip_name, _leg_clip_maker in (("slash_step", make_weak1_step), ("combo_step", make_weak2_step),
                                        ("combo_finish", make_weak3_finish)):
    if ONLY is None or _leg_clip_name in ONLY:
        _leg_clip = _leg_clip_maker(_leg_clip_name)
        if _leg_clip is not None:
            report_retarget(_leg_clip, PREVIEW_DIR)


# --- アニメーション(1アクション1ファイル) ---
armature.data.pose_position = "POSE"
ad = armature.animation_data or armature.animation_data_create()
ad.use_nla = False  # NLA トラックの動きを混ぜない(アクション単体で評価する)
for track in ad.nla_tracks:
    track.mute = True

select_only([armature])
exported = []
for action in bpy.data.actions:
    start, end = action.frame_range
    if end - start < 1.0 or not action_moves(action):
        print("SKIP %s (動きなし)" % action.name)
        continue
    if ONLY is not None and clip_name(action.name) not in ONLY:
        continue
    ad.action = action
    if hasattr(ad, "action_slot") and hasattr(action, "slots") and action.slots:
        ad.action_slot = action.slots[0]
    scene.frame_start = int(round(start))
    scene.frame_end = int(round(end))
    name = clip_name(action.name)
    path = os.path.join(ANIM_DIR, "Knight_%s.fbx" % name)
    bpy.ops.export_scene.fbx(
        filepath=path,
        object_types={"ARMATURE"},
        bake_anim=True,
        bake_anim_use_all_bones=True,
        bake_anim_use_nla_strips=False,
        bake_anim_use_all_actions=False,
        bake_anim_force_startend_keying=True,
        bake_anim_step=1.0,
        bake_anim_simplify_factor=0.0,
        **COMMON,
    )
    seconds = (end - start) / (scene.render.fps / scene.render.fps_base)
    exported.append((name, action.name, start, end, seconds))
    print("EXPORT anim %-20s <- %-18s frames %g-%g (%.2fs)" % (name, action.name, start, end, seconds))

# --- ゲーム用のテクスチャ ---
# マテリアル名 → 販売元のテクスチャ(Knight.zip の中のパス。末尾の _BaseColor.png / _Metallic.png を除いた部分)。
# ゲームはマテリアル名と同じ名前の画像をテクスチャ置き場から探す(.blend のマテリアルに画像がつながっていないため)。
TEXTURE_SOURCES = {
    "arms": "textures/knight_arms__arms",
    "chest": "textures/knight_chest__chest",
    "cloak": "textures/knight_cloak__cloak_001",
    "helmet": "textures/knight_helmet__helmet",
    "leather": "textures/knight_leather__leather",
    "legs": "textures/knight_legs__legs_001",
    "tabart": "textures/knight_tabart__tabart",
    "dagger": "dagger/dagger_dagger",
    "bastard sword": "sword/sword_bastard_sword",
}
TEXTURE_SIZE = 2048
# 金属の部分をどれだけ暗くするか(1 で真っ黒、0 で元のまま)。
METAL_DARKEN = 0.6


def make_game_textures(source_dir):
    """PBR 用のベースカラーを、このゲームのシェーダー(拡散光だけ)向けに直して置く。

    販売元のテクスチャは PBR(ベースカラー+金属度)で、鎧の金属部分のベースカラーは明るい灰色(平均0.63)。
    PBR では金属は拡散光を返さず映り込みで暗く見えるが、このゲームはベースカラーをそのまま拡散光に使うので、
    鎧が白っぽく見えた。金属度に応じて暗くする: 色 × (1 - METAL_DARKEN × 金属度)。
    4K のままだと読み込みが重いので 2K へ縮める。
    """
    import numpy as np

    for material, prefix in TEXTURE_SOURCES.items():
        base_path = os.path.join(source_dir, prefix + "_BaseColor.png")
        metal_path = os.path.join(source_dir, prefix + "_Metallic.png")
        if not os.path.exists(base_path):
            print("TEXTURE skip %s (not found: %s)" % (material, base_path))
            continue
        base = bpy.data.images.load(base_path)
        base.scale(TEXTURE_SIZE, TEXTURE_SIZE)
        pixels = np.empty(TEXTURE_SIZE * TEXTURE_SIZE * 4, dtype=np.float32)
        base.pixels.foreach_get(pixels)
        pixels = pixels.reshape(-1, 4)
        mean_before = float(pixels[:, :3].mean())
        if os.path.exists(metal_path):
            metal = bpy.data.images.load(metal_path)
            metal.scale(TEXTURE_SIZE, TEXTURE_SIZE)
            metal_pixels = np.empty(TEXTURE_SIZE * TEXTURE_SIZE * 4, dtype=np.float32)
            metal.pixels.foreach_get(metal_pixels)
            metallic = metal_pixels.reshape(-1, 4)[:, 0]
            pixels[:, :3] *= (1.0 - METAL_DARKEN * metallic)[:, None]
            bpy.data.images.remove(metal)
        pixels[:, 3] = 1.0
        out = bpy.data.images.new("game_" + material, TEXTURE_SIZE, TEXTURE_SIZE, alpha=False)
        out.pixels.foreach_set(pixels.ravel())
        out.filepath_raw = os.path.join(OUTPUT_DIR, material + ".png")
        out.file_format = "PNG"
        out.save()
        print("TEXTURE %-14s mean %.2f -> %.2f" % (material, mean_before, float(pixels[:, :3].mean())))
        bpy.data.images.remove(out)
        bpy.data.images.remove(base)


if TEXTURE_DIR:
    make_game_textures(TEXTURE_DIR)

with open(os.path.join(OUTPUT_DIR, "export_list.txt"), "w", encoding="utf-8") as f:
    f.write("fps=%g\n" % (scene.render.fps / scene.render.fps_base))
    for name, src, start, end, seconds in exported:
        f.write("anim/Knight_%s.fbx\t%s\tframes %g-%g\t%.2fs\n" % (name, src, start, end, seconds))
print("DONE %d clips -> %s" % (len(exported), OUTPUT_DIR))
