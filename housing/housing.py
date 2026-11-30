# -*- coding: utf-8 -*-
# ESP32-S3 블루투스 키보드 어댑터 하우징 (쐐기형 스탠드) - Blender 파이썬 스크립트
#
# 실행:  /Applications/Blender.app/Contents/MacOS/Blender -b --python housing.py
#        (그림 없이 빨리 확인만:  ... --python housing.py -- --no-render)
#        (창으로 열어 보기: -b 를 뺀다. 부품을 벌려서 보려면 끝에 -- --explode)
#
# 하는 일: 장면을 비우고 → 본체/바닥판 두 부품을 새로 만들고 → 물샐틈없는 메시인지 검사하고
#          → out/body.stl, out/base.stl 로 내보내고 → 미리보기 그림을 그린다.
# 단위는 전부 mm. (Blender 단위 1 = 1 mm, STL 파일도 그대로 mm)
#
# 좌표: X = 좌우(가운데가 0), Y = 앞뒤(앞이 0), Z = 높이(책상 면이 0)

import bpy
import bmesh
import math
import os
import struct
import sys
from mathutils import Matrix, Vector

# =====================================================================
#  치수 (mm)  --  부품을 실측한 뒤 여기 숫자만 고치면 된다.
#  "임시" 라고 적힌 값은 아직 재 보지 않은 추정값이다.
# =====================================================================

# ---------- 하우징 겉모양 ----------
BODY_W   = 111.0   # 전체 폭 (좌우)
DEPTH    = 80.0    # 앞뒤 길이
FRONT_H  = 30.0    # 앞쪽 높이. 윗면의 평평한 부분을 없애 경사가 낮아진 만큼, 앞쪽 핀 위 공간을 지키려고 28 에서 올림
REAR_H   = 68.0    # 뒤쪽 높이. 초안은 58, 같은 이유로 10 올림 (임시)
TOP_FLAT = 0.0     # 뒤쪽 윗면의 평평한 부분 길이. 0 이면 경사면이 뒷벽까지 이어진다 (서포트 없이 출력하기 쉽다)
WALL     = 2.4     # 벽 두께
EDGE_R   = 1.5     # 본체 바깥 모서리를 둥글리는 크기 (0 = 뾰족하게). 바닥에 닿는 모서리는 그대로 둔다
EDGE_SEGMENTS = 6  # 둥근 모서리를 나누는 면의 수
CLR      = 0.2     # 끼움 여유 (한쪽당)
PLATE_T  = 2.4     # 바닥판 두께

# ---------- 화면 모듈 (3.5인치, 가로로 눕혀서 장착) ----------
DISP_PCB_W      = 98.1   # 화면 기판 가로 (실측)
DISP_PCB_H      = 55.6   # 화면 기판 세로 (실측: 유리와 같음)
DISP_PCB_T      = 1.6    # 화면 기판 두께 (임시)
DISP_HOLE_DX    = 92.95  # 기판 나사 구멍 간격, 가로 (실측 91.95 + 출력물에서 맞춰 본 보정 1.0)
DISP_HOLE_DY    = 49.45  # 기판 나사 구멍 간격, 세로 (실측: 구멍 안쪽 가장자리 사이 46.3 + 지름 3.15)
DISP_HOLE_D     = 3.15   # 기판 나사 구멍 지름 (실측)
DISP_GLASS_W    = 86.6   # 유리(액정 덩어리) 가로 (실측)
DISP_GLASS_H    = 55.6   # 유리(액정 덩어리) 세로 (실측)
DISP_GLASS_T    = 4.0    # 기판 앞면에서 유리 앞면까지 높이 (임시)
DISP_VIEW_W     = 76.1   # 실제로 그림이 나오는 영역 가로 (실측: 유리 86.6 - 왼쪽 2.8 - 오른쪽 7.7)
DISP_VIEW_H     = 50.0   # 실제로 그림이 나오는 영역 세로 (실측: 유리 55.6 - 위 2.8 - 아래 2.8)
DISP_GLASS_DX   = 0.0    # 유리 중심이 나사 구멍 중심에서 벗어난 거리, 가로 (임시)
DISP_GLASS_DY   = 0.0    # 유리 중심이 나사 구멍 중심에서 벗어난 거리, 세로(경사 위쪽이 +) (임시)
DISP_VIEW_DX    = -2.45  # 그림 영역 중심이 나사 구멍 중심에서 벗어난 거리, 가로 (실측: 앞에서 볼 때 왼쪽으로 쏠림)
DISP_VIEW_DY    = 0.0    # 그림 영역 중심이 나사 구멍 중심에서 벗어난 거리, 세로 (실측)
DISP_BACK_COMP  = 2.5    # 기판 뒷면에 튀어나온 부품 높이 (SD 슬롯 등) (임시)
DISP_HEADER_SIDE  = 1    # 14핀 헤더가 있는 짧은 변: 앞에서 볼 때 오른쪽 +1, 왼쪽 -1 (확인)
DISP_HEADER_LEN   = 35.6 # 14핀 헤더 길이 (2.54 x 14)
DISP_HEADER_CLEAR = 25.0 # 헤더 뒤로 점퍼선에 필요한 공간 (검사와 그림에만 쓰임)

DISP_SHIFT_X     = 2.45  # 화면을 경사면 가운데에서 좌우로 옮기는 거리
DISP_SHIFT_SLOPE = 0.0   # 화면을 경사면 가운데에서 위쪽(+)으로 옮기는 거리
WINDOW_MARGIN    = 0.5   # 창을 그림 영역보다 사방으로 얼마나 크게 뚫을지
WINDOW_CHAMFER   = 1.0   # 창 바깥쪽 모서리를 비스듬히 깎는 크기 (0 = 안 깎음)
DISP_POCKET_DEPTH = 1.0  # 유리가 들어앉도록 벽 안쪽을 파는 깊이 (0 = 안 팜)
DISP_POCKET_CLR   = 0.3  # 유리 자리 여유 (한쪽당)
DISP_SCREW_D     = 3.0   # 화면 고정 나사 굵기: M3 = 3.0, M2.5 = 2.5
DISP_SCREW_LEN   = 6.0   # 화면 고정 나사 길이. 구멍보다 길면 남는 만큼 나사 머리 밑에 고리(스페이서)를 끼운다
DISP_SPACER_D    = 6.5   # 고리 바깥 지름
DISP_PILOT_UNDER = 0.2   # 나사가 플라스틱을 파고들도록 구멍을 나사보다 작게 하는 양
DISP_BOSS_D      = 6.0   # 화면 나사 기둥 지름
DISP_FRONT_SKIN  = 0.8   # 나사 구멍이 앞면을 뚫지 않도록 남기는 두께
DISP_SPACER_MIN  = 0.6   # 고리가 이보다 얇게 나오면 고리 없이 조인다 (나사 끝이 구멍 바닥에 그만큼 가까워진다)
DISP_ACCESS_D    = 5.0   # 위쪽 화면 나사를 조일 드라이버가 지나가도록 뒷벽에 뚫는 구멍 지름 (0 = 안 뚫음)
DISP_TOP_HOOKS   = True  # 화면 위쪽을 나사 대신 걸이로 잡는다 (위쪽 나사는 드라이버가 뒷벽에 막혀 조일 수 없다)
HOOK_U           = 28.0  # 걸이 두 개의 위치: 화면 가운데에서 좌우로 떨어진 거리
HOOK_W           = 12.0  # 걸이 하나의 폭
HOOK_OVERLAP     = 1.5   # 걸이가 기판 위쪽 가장자리를 덮는 길이 (= 끼울 때 밀어 올리는 거리)
HOOK_GAP         = 0.4   # 기판 위쪽 끝과 걸이 기둥 사이 틈
HOOK_PLAY        = 0.2   # 기판 뒷면 모서리와 걸이 사이 틈
HOOK_RIB_T       = 3.0   # 걸이 기둥 두께
HOOK_TIP_T       = 1.2   # 걸이 끝 두께

# ---------- 개발보드 (ESP32-S3 DevKitC 형, 44핀, 핀이 납땜됨, 나사 구멍 없음) ----------
BOARD_FLIPPED    = True   # True: 뒤집어 단다 (핀이 위, 부품이 아래). 점퍼선을 위에서 꽂는다
BOARD_STANDOFF   = 4.0    # 뒤집었을 때: 바닥판에서 부품(모듈 깡통, USB 단자)이 얹히는 면까지 높이
BOARD_PIN_LEN    = 8.5    # 기판에서 핀 끝까지 길이 (임시)
BOARD_PIN_COUNT  = 22     # 한 줄의 핀 수
BOARD_FIRST_USED_PIN = 2  # 뒤집었을 때: 안테나 쪽에서 세어 점퍼를 꽂는 첫 핀. 1번(3V3)은 위가 낮아 비워 둔다
BOARD_JUMPER_ROOM = 19.0  # 뒤집었을 때: 점퍼를 꽂는 핀 위로 필요한 공간 (핀 받침 2.5 + 커넥터 14 + 선 꺾임) (임시)
BOARD_L          = 56.8   # 개발보드 길이 (실측)
BOARD_W          = 28.4   # 개발보드 폭 (실측)
BOARD_MODULE_W   = 17.5   # ESP32 모듈(안테나 쪽 깡통) 폭 (실측)
BOARD_T          = 1.6    # 개발보드 기판 두께 (임시)
BOARD_ANT_OVERHANG = 6.0  # 모듈의 안테나 부분이 기판 앞쪽 끝보다 튀어나온 길이 (임시). 폭은 BOARD_MODULE_W
BOARD_ANT_CLR    = 0.5    # 안테나 돌출부가 지나가는 홈의 여유 (한쪽당)
BOARD_PIN_PITCH  = 25.4   # 두 핀 줄 사이 거리 (임시)
BOARD_PIN_CLEARANCE = 20.0  # 핀 쪽에 필요한 공간: 핀 + 점퍼 커넥터 + 선 꺾임 (임시).
                            # 바로 달면 기판 밑면에서 바닥판까지, 뒤집으면 기판 위로 필요한 공간이다
BOARD_TOP_COMP   = 3.2    # 기판 윗면 부품 높이 (ESP32 모듈 깡통) (임시)
BOARD_OFFSET_X   = 0.0    # 개발보드를 좌우로 옮기는 거리
BOARD_REAR_GAP   = 1.0    # USB 단자 끝과 뒷벽 안쪽 면 사이 틈
USB_SPACING      = 10.8   # USB-C 단자 두 개의 중심 간격. 두 단자의 바깥 폭 19.8(실측) - 단자 폭 9.0(임시)
USB_OVERHANG     = 1.0    # USB 단자가 기판 끝보다 튀어나온 길이 (임시)
USB_BODY_W       = 9.0    # USB-C 단자 하나의 폭 (임시)
USB_CENTER_ABOVE_PCB = 1.6  # 기판의 부품 면에서 USB 단자 중심까지 높이 (임시)
USB_PLUG_W       = 12.5   # USB-C 케이블 손잡이(플라스틱 부분) 폭 (임시)
USB_PLUG_H       = 7.0    # USB-C 케이블 손잡이 높이 (임시)
USB_SLOT_MARGIN  = 1.0    # 뒷벽 USB 구멍의 여유 (한쪽당)
USB_WEB_T        = 1.0    # 뒷벽 안쪽에 남기는 얇은 벽 두께. 단자만 지나가는 작은 구멍이 뚫려 기판을 가린다.
                          # 0 = 얇은 벽 없이 손잡이 크기 구멍을 통째로 뚫는다 (기판이 보인다)
USB_PORT_MARGIN  = 0.5    # 얇은 벽의 단자 구멍 여유 (좌우 한쪽당)
USB_PORT_MARGIN_Z = 0.3   # 얇은 벽의 단자 구멍 여유 (위아래 한쪽당). 크면 기판이 보인다
USB_MARK_ON      = "body"  # 포트 표시(COM, HOST)를 새기는 곳. "body" = 본체 뒷벽의 USB 구멍 위,
                          # "base" = 바닥판 뒤쪽 턱 (높이 3.5mm 라 글자 높이 3.0, 폭 1.9, 획 0.6, 간격 0.5 까지만 들어간다),
                          # "" = 표시 없음
USB_MARK_DEPTH   = 0.3    # 표시를 새기는 깊이
USB_MARK_H       = 4.0    # 표시 글자 높이
USB_MARK_W       = 2.6    # 표시 글자 폭 (M 은 더 넓다)
USB_MARK_STROKE  = 0.8    # 표시 글자 획 굵기
USB_MARK_GAP     = 0.7    # 표시 글자 사이 간격
USB_MARK_WORD_GAP = 2.5   # 두 낱말 사이 간격
USB_MARK_RAISE   = 1.5    # 본체에 새길 때: USB 구멍 윗변에서 글자 밑까지 거리
USB_HOST_SIDE    = -1     # 호스트(USB) 포트가 있는 쪽. 1 = 뒤에서 볼 때 왼쪽, -1 = 오른쪽.
                          # 보드를 뒤집어 달아 오른쪽이다 (확인함)
USB_SLOT_OPEN    = True   # True: 본체의 USB 구멍을 아래 끝까지 터 놓고, 구멍 밑은 바닥판에서 올라온 턱이 막는다.
                          # 본체를 눕혀 출력할 때 구멍 위에 다리(브리지)가 생기지 않는다

# ---------- 개발보드 받침 (바닥판 위, 보드의 양 끝을 받친다) ----------
CRADLE_W       = 20.0   # 받침대 폭. 두 핀 줄 사이에 들어가야 한다 (임시)
CRADLE_LEDGE   = 5.0    # 보드 끝에서 안쪽으로 받치는 길이 (임시)
CRADLE_STOP_T  = 2.0    # 보드 앞쪽 끝을 막는 벽 두께
CRADLE_CHEEK_T = 2.0    # 보드 옆을 잡는 기둥 두께
CRADLE_CHEEK_L = 5.0    # 보드 옆을 잡는 기둥 길이
CRADLE_NUB     = 0.8    # 앞쪽 벽에서 보드 위로 내민 걸림턱 크기 (0 = 없음)
CRADLE_NUB_W   = 4.0    # 걸림턱 폭 (보드 양 모서리에 하나씩)

# ---------- 본체와 바닥판을 잇는 나사 (M3 4개) ----------
BASE_BOSS_W      = 7.0   # 본체 안쪽 네 귀퉁이 나사 기둥의 한 변
BASE_BOSS_H      = 8.0   # 나사 기둥 높이 (나사가 물리는 깊이)
BASE_PILOT_D     = 2.9   # M3 나사가 직접 물리는 구멍 지름
BASE_HOLE_D      = 3.4   # 바닥판에서 M3 나사가 지나가는 구멍 지름
BASE_HEAD_D      = 6.2   # 나사 머리가 들어가는 자리 지름
BASE_HEAD_RECESS = 1.2   # 나사 머리 자리 깊이 (0 = 없음)

# ---------- 고무발 자리 (선택) ----------
FOOT_D       = 8.4    # 고무발 자리 지름 (8 mm 고무발 기준) (임시)
FOOT_RECESS  = 0.6    # 고무발 자리 깊이 (0 = 없음)
FOOT_INSET_X = 16.0   # 바닥판 좌우 끝에서 고무발 중심까지
FOOT_INSET_Y = 8.0    # 바닥판 앞뒤 끝에서 고무발 중심까지

# ---------- 출력 설정 ----------
CYL_SEGMENTS      = 48    # 원을 몇 각형으로 만들지
EXPORT_BODY_PRINT_ORIENTATION = True  # body.stl 을 경사면이 바닥에 닿게 눕혀서 저장
SHOW_DUMMY_PARTS  = True  # 미리보기 그림에 화면/개발보드 모형을 같이 그림 (STL 에는 안 들어감)
RENDER_W, RENDER_H = 1200, 900  # 미리보기 그림 크기

# =====================================================================
#  여기부터는 계산과 모델링. 보통은 고칠 필요가 없다.
# =====================================================================

EPS = 0.5  # 부품끼리 합칠 때 서로 겹치게 하는 양

RUN = DEPTH - TOP_FLAT                 # 경사면의 수평 길이
RISE = REAR_H - FRONT_H                # 경사면의 높이 차
SLOPE = math.atan2(RISE, RUN)          # 경사각 (라디안)
SIN, COS, TAN = math.sin(SLOPE), math.cos(SLOPE), math.tan(SLOPE)
HALF_W = BODY_W / 2

# 경사면 기준 좌표계: u = 좌우, v = 경사를 따라 위쪽, w = 경사면 바깥쪽. 원점 = 화면 중심(바깥 면)
_slope_origin = (Vector((DISP_SHIFT_X, RUN / 2, FRONT_H + RISE / 2))
                 + Vector((0, COS, SIN)) * DISP_SHIFT_SLOPE)
M_SLOPE = Matrix((
    (1, 0, 0, _slope_origin.x),
    (0, COS, -SIN, _slope_origin.y),
    (0, SIN, COS, _slope_origin.z),
    (0, 0, 0, 1),
))

W_INNER = -WALL                                   # 경사 벽 안쪽 면
W_GLASS = -(WALL - DISP_POCKET_DEPTH)             # 유리 앞면이 닿는 면
W_PCB_FRONT = W_GLASS - DISP_GLASS_T              # 화면 기판 앞면
W_PCB_BACK = W_PCB_FRONT - DISP_PCB_T             # 화면 기판 뒷면

# 개발보드 위치
if USB_WEB_T > 0:
    # 기판 끝을 뒷벽 안쪽 면에 붙인다. USB 단자는 벽 속으로 들어가 얇은 벽의 구멍에 놓인다
    BOARD_Y_REAR = DEPTH - WALL - CLR
else:
    BOARD_Y_REAR = DEPTH - WALL - BOARD_REAR_GAP - USB_OVERHANG   # 기판 뒤쪽 끝
BOARD_Y_FRONT = BOARD_Y_REAR - BOARD_L                        # 기판 앞쪽 끝
if BOARD_FLIPPED:
    BOARD_SUPPORT_Z = PLATE_T + BOARD_STANDOFF                # 받침 윗면: 모듈 깡통과 USB 단자가 얹힌다
    BOARD_Z_BOT = BOARD_SUPPORT_Z + BOARD_TOP_COMP            # 기판 밑면 (부품이 달린 면)
else:
    BOARD_Z_BOT = PLATE_T + BOARD_PIN_CLEARANCE               # 기판 밑면 (핀이 나온 면)
    BOARD_SUPPORT_Z = BOARD_Z_BOT                             # 받침 윗면: 기판 양 끝이 얹힌다
BOARD_Z_TOP = BOARD_Z_BOT + BOARD_T                           # 기판 윗면
USB_Z = (BOARD_Z_BOT - USB_CENTER_ABOVE_PCB if BOARD_FLIPPED  # USB 단자 중심 높이
         else BOARD_Z_TOP + USB_CENTER_ABOVE_PCB)
USB_SLOT_W = USB_SPACING + USB_PLUG_W + 2 * USB_SLOT_MARGIN
USB_SLOT_H = USB_PLUG_H + 2 * USB_SLOT_MARGIN
USB_SLOT_BOTTOM = USB_Z - USB_SLOT_H / 2                       # USB 구멍의 아래 변
USB_PORT_HW = USB_SPACING / 2 + USB_BODY_W / 2 + USB_PORT_MARGIN  # 단자 구멍 폭의 절반
USB_PORT_BOTTOM = USB_Z - USB_CENTER_ABOVE_PCB - USB_PORT_MARGIN_Z
USB_PORT_TOP = USB_Z + USB_CENTER_ABOVE_PCB + USB_PORT_MARGIN_Z
USB_WEB_Y = DEPTH - WALL + USB_WEB_T                           # 얇은 벽의 바깥 면
CRADLE_STOP_TOP = BOARD_Z_TOP + 0.2 + CRADLE_NUB + 0.6        # 앞쪽 막음벽 꼭대기

DISP_HOLE_DEPTH = -DISP_FRONT_SKIN - W_PCB_FRONT               # 화면 기판 앞면에서 나사 구멍 바닥까지
# 나사 끝이 구멍 바닥에서 0.3 떨어지도록, 남는 길이를 고리 두께로 돌린다
# 레이어 높이 0.2 로 딱 떨어지게 0.2 단위로 올림한다
DISP_SPACER_T = max(0.0, math.ceil(round((DISP_SCREW_LEN - DISP_PCB_T - (DISP_HOLE_DEPTH - 0.3)) / 0.2, 3)) * 0.2)
if DISP_SPACER_T < DISP_SPACER_MIN:                             # 한두 층짜리 고리는 쓸모가 없어 만들지 않는다
    DISP_SPACER_T = 0.0

HERE = os.path.dirname(os.path.abspath(__file__))
OUT_DIR = os.path.join(HERE, "out")


# ---------------------------------------------------------------------
#  기본 도형 만들기
# ---------------------------------------------------------------------
def _finish(name, bm):
    """bmesh 를 장면의 메시 물체로 바꾼다."""
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    return ob


def box(name, x0, x1, y0, y1, z0, z1, matrix=None):
    """축에 나란한 상자. matrix 를 주면 그 좌표계 안의 상자가 된다."""
    bm = bmesh.new()
    m = (Matrix.Translation(((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2))
         @ Matrix.Diagonal((abs(x1 - x0), abs(y1 - y0), abs(z1 - z0), 1)))
    if matrix is not None:
        m = matrix @ m
    bmesh.ops.create_cube(bm, size=1.0, matrix=m)
    return _finish(name, bm)


def cyl(name, d, cx, cy, z0, z1, matrix=None):
    """Z 방향 원기둥 (matrix 를 주면 그 좌표계의 Z 방향)."""
    bm = bmesh.new()
    m = Matrix.Translation((cx, cy, (z0 + z1) / 2))
    if matrix is not None:
        m = matrix @ m
    bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=False, segments=CYL_SEGMENTS,
                          radius1=d / 2, radius2=d / 2, depth=abs(z1 - z0), matrix=m)
    return _finish(name, bm)


def prism(name, pts, direction):
    """3D 점들로 된 평평한 다각형을 direction 만큼 밀어낸 기둥."""
    bm = bmesh.new()
    face = bm.faces.new([bm.verts.new(p) for p in pts])
    ext = bmesh.ops.extrude_face_region(bm, geom=[face])
    bmesh.ops.translate(bm, vec=Vector(direction),
                        verts=[e for e in ext["geom"] if isinstance(e, bmesh.types.BMVert)])
    return _finish(name, bm)


def prism_x(name, pts_yz, x0, x1):
    """옆에서 본 단면(Y,Z)을 X 방향으로 밀어낸 기둥."""
    return prism(name, [(x0, y, z) for y, z in pts_yz], (x1 - x0, 0, 0))


def prism_y(name, pts_xz, y0, y1):
    """앞에서 본 단면(X,Z)을 Y 방향으로 밀어낸 기둥."""
    return prism(name, [(x, y0, z) for x, z in pts_xz], (0, y1 - y0, 0))


def frustum(name, hw0, hh0, w0, hw1, hh1, w1, cx, cy, matrix):
    """크기가 다른 두 사각형을 이은 도형 (창 모서리를 비스듬히 깎는 데 씀)."""
    bm = bmesh.new()
    lo = [bm.verts.new(matrix @ Vector((cx + sx * hw0, cy + sy * hh0, w0)))
          for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    hi = [bm.verts.new(matrix @ Vector((cx + sx * hw1, cy + sy * hh1, w1)))
          for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    bm.faces.new(lo)
    bm.faces.new(hi)
    for i in range(4):
        j = (i + 1) % 4
        bm.faces.new((lo[i], lo[j], hi[j], hi[i]))
    return _finish(name, bm)


def join(name, objs):
    """서로 떨어져 있는 도형들을 한 물체로 묶는다 (불리언 횟수를 줄이려고)."""
    bm = bmesh.new()
    for ob in objs:
        bm.from_mesh(ob.data)
        bpy.data.meshes.remove(ob.data)   # 물체도 함께 지워진다
    return _finish(name, bm)


def boolean(target, tool, op):
    """target 에 tool 을 더하거나(UNION) 빼거나(DIFFERENCE) 겹친 부분만 남기고(INTERSECT) 적용한다."""
    mod = target.modifiers.new("bool", "BOOLEAN")
    mod.operation = op
    mod.solver = "EXACT"
    mod.object = tool
    dg = bpy.context.evaluated_depsgraph_get()
    new_mesh = bpy.data.meshes.new_from_object(target.evaluated_get(dg))
    target.modifiers.remove(mod)
    old = target.data
    target.data = new_mesh
    new_mesh.name = target.name
    bpy.data.meshes.remove(old)
    bpy.data.meshes.remove(tool.data)     # 도구 물체도 함께 지워진다
    return target


def union(target, *tools):
    for t in tools:
        boolean(target, t, "UNION")
    return target


def cut(target, *tools):
    for t in tools:
        boolean(target, t, "DIFFERENCE")
    return target


def cleanup(ob):
    """불리언 뒤에 남는 겹친 점을 정리한다."""
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-5)
    bmesh.ops.dissolve_degenerate(bm, edges=bm.edges, dist=1e-6)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(ob.data)
    bm.free()


# ---------------------------------------------------------------------
#  본체
# ---------------------------------------------------------------------
def outer_profile():
    """옆에서 본 바깥 단면 (Y, Z)."""
    if TOP_FLAT <= 0:
        return [(0, 0), (DEPTH, 0), (DEPTH, REAR_H), (0, FRONT_H)]
    return [(0, 0), (DEPTH, 0), (DEPTH, REAR_H), (RUN, REAR_H), (0, FRONT_H)]


def inner_profile():
    """벽 두께만큼 안으로 들어간 단면. 바닥은 뚫려 있도록 아래로 더 내린다."""
    z_front = FRONT_H + WALL * TAN - WALL / COS            # 앞벽 안쪽 면과 경사 안쪽 면이 만나는 높이
    if z_front < PLATE_T + 1:
        raise ValueError("FRONT_H 가 너무 작다.")
    y_top = (RISE - WALL + WALL / COS) / TAN               # 경사 안쪽 면과 윗면 안쪽 면이 만나는 곳
    if y_top > DEPTH - WALL - 0.1:
        # 윗면 안쪽에 평평한 부분이 없다: 경사 안쪽 면이 뒷벽 안쪽 면까지 그대로 이어진다
        z_rear = z_front + (DEPTH - 2 * WALL) * TAN
        return [(WALL, -1), (DEPTH - WALL, -1), (DEPTH - WALL, z_rear), (WALL, z_front)]
    return [(WALL, -1), (DEPTH - WALL, -1), (DEPTH - WALL, REAR_H - WALL),
            (y_top, REAR_H - WALL), (WALL, z_front)]


def display_hole_positions():
    return [(sx * DISP_HOLE_DX / 2, sy * DISP_HOLE_DY / 2) for sx in (-1, 1) for sy in (-1, 1)]


def display_screw_positions():
    """실제로 나사를 조이는 자리. 걸이를 쓰면 아래쪽 두 개뿐이다."""
    return [(u, v) for u, v in display_hole_positions() if v < 0 or not DISP_TOP_HOOKS]


def display_slide():
    """걸이 밑으로 밀어 넣기 전에 화면을 아래로 내려놓는 거리."""
    return HOOK_OVERLAP + 0.3 if DISP_TOP_HOOKS else 0.0


def build_hook(name, u):
    """기판 위쪽 가장자리를 덮는 걸이. 밑면이 45도라 경사면을 바닥에 놓고 출력할 때 서포트가 필요 없다."""
    top = DISP_PCB_H / 2
    vr = top + HOOK_GAP
    wb = W_PCB_BACK - HOOK_PLAY
    w_top = wb - HOOK_OVERLAP - HOOK_TIP_T
    pts = [(vr, W_INNER + EPS), (vr, wb + HOOK_GAP), (top - HOOK_OVERLAP, wb - HOOK_OVERLAP),
           (top - HOOK_OVERLAP, w_top), (vr + HOOK_RIB_T, w_top), (vr + HOOK_RIB_T, W_INNER + EPS)]
    p0 = [M_SLOPE @ Vector((u - HOOK_W / 2, v, w)) for v, w in pts]
    d = (M_SLOPE @ Vector((u + HOOK_W / 2, 0, 0))) - (M_SLOPE @ Vector((u - HOOK_W / 2, 0, 0)))
    return prism(name, p0, d)


def base_boss_centers():
    x = HALF_W - WALL - BASE_BOSS_W / 2
    return [(sx * x, y) for sx in (-1, 1)
            for y in (WALL + BASE_BOSS_W / 2, DEPTH - WALL - BASE_BOSS_W / 2)]


def outer_solid(name):
    """본체의 겉모양. 바닥에 닿는 모서리만 빼고 바깥 모서리를 둥글린다."""
    ob = prism_x(name, outer_profile(), -HALF_W, HALF_W)
    if EDGE_R <= 0:
        return ob
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    edges = [e for e in bm.edges if max(v.co.z for v in e.verts) > 1e-6]
    bmesh.ops.bevel(bm, geom=edges, offset=EDGE_R, offset_type="OFFSET", segments=EDGE_SEGMENTS,
                    profile=0.5, affect="EDGES", clamp_overlap=True)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(ob.data)
    bm.free()
    return ob


def build_body():
    body = outer_solid("body")
    cut(body, prism_x("cavity", inner_profile(), -HALF_W + WALL, HALF_W - WALL))

    # 유리가 들어앉는 자리 (벽 안쪽을 얕게 판다)
    if DISP_POCKET_DEPTH > 0:
        hw = DISP_GLASS_W / 2 + DISP_POCKET_CLR
        hh = DISP_GLASS_H / 2 + DISP_POCKET_CLR
        cut(body, box("pocket", DISP_GLASS_DX - hw, DISP_GLASS_DX + hw,
                      DISP_GLASS_DY - hh - display_slide(), DISP_GLASS_DY + hh,
                      W_INNER - 1, W_GLASS, M_SLOPE))

    # 화면 창
    hw = DISP_VIEW_W / 2 + WINDOW_MARGIN
    hh = DISP_VIEW_H / 2 + WINDOW_MARGIN
    cut(body, box("window", DISP_VIEW_DX - hw, DISP_VIEW_DX + hw,
                  DISP_VIEW_DY - hh, DISP_VIEW_DY + hh, W_INNER - 2, 2, M_SLOPE))
    if WINDOW_CHAMFER > 0:
        c = WINDOW_CHAMFER
        cut(body, frustum("chamfer", hw, hh, -c, hw + c + 1, hh + c + 1, 1,
                          DISP_VIEW_DX, DISP_VIEW_DY, M_SLOPE))

    # 안쪽에 붙는 것들: 화면 나사 기둥 4개 + 바닥판 나사 기둥 4개
    adds = []
    for i, (u, v) in enumerate(display_hole_positions()):
        adds.append(cyl("disp_boss%d" % i, DISP_BOSS_D, u, v, W_PCB_FRONT, W_INNER + EPS, M_SLOPE))
    if DISP_TOP_HOOKS:
        adds += [build_hook("hook%d" % i, sx * HOOK_U) for i, sx in enumerate((-1, 1))]
    z0 = PLATE_T
    for sx in (-1, 1):
        xw = sx * (HALF_W - WALL + EPS)                 # 옆벽 속으로 조금 파고든 위치
        xi = sx * (HALF_W - WALL - BASE_BOSS_W)         # 기둥의 안쪽 면
        # 윗면을 45도로 비스듬히 만들어, 경사면을 바닥에 놓고 출력할 때 서포트가 필요 없게 한다
        pts = [(xw, z0), (xi, z0), (xi, z0 + BASE_BOSS_H),
               (xw, z0 + BASE_BOSS_H + BASE_BOSS_W + EPS)]
        adds.append(prism_y("base_boss_f", pts, WALL - EPS, WALL + BASE_BOSS_W))
        adds.append(prism_y("base_boss_r", pts, DEPTH - WALL - BASE_BOSS_W, DEPTH - WALL + EPS))
    union(body, *adds)

    # 나사 구멍이 유리 바로 옆이라 기둥이 유리 자리를 침범한다. 유리가 지나가는 만큼 기둥 옆을 깎는다
    hw = DISP_GLASS_W / 2 + DISP_POCKET_CLR
    hh = DISP_GLASS_H / 2 + DISP_POCKET_CLR
    cut(body, box("glass_keepout", DISP_GLASS_DX - hw, DISP_GLASS_DX + hw,
                  DISP_GLASS_DY - hh - display_slide(), DISP_GLASS_DY + hh, W_PCB_FRONT - 1, W_GLASS, M_SLOPE))

    # 혹시 밖으로 삐져나온 부분이 있으면 겉모양에 맞춰 잘라낸다
    boolean(body, outer_solid("outer_trim"), "INTERSECT")

    # 나사 구멍 (모두 막힌 구멍)
    pilot_d = DISP_SCREW_D - DISP_PILOT_UNDER
    holes = [cyl("disp_pilot", pilot_d, u, v, W_PCB_FRONT - 1, -DISP_FRONT_SKIN, M_SLOPE)
             for u, v in display_screw_positions()]
    holes += [cyl("base_pilot", BASE_PILOT_D, x, y, PLATE_T - 1, PLATE_T + BASE_BOSS_H)
              for x, y in base_boss_centers()]
    cut(body, join("holes", holes))

    # 위쪽 화면 나사는 나사 방향으로 곧게 가면 뒷벽에 막힌다. 그 자리의 뒷벽에 드라이버 구멍을 낸다
    if DISP_ACCESS_D > 0 and not DISP_TOP_HOOKS:
        cut(body, join("access", [cyl("disp_access", DISP_ACCESS_D, u, v, W_PCB_BACK - 250, W_PCB_BACK - 12, M_SLOPE)
                                  for u, v in display_hole_positions() if v > 0]))

    # 뒷벽 USB 구멍 (USB-C 케이블 두 개의 손잡이가 통째로 지나가는 크기)
    # USB_WEB_T > 0 이면 손잡이 크기 구멍은 벽 바깥쪽만 파고, 안쪽 얇은 벽에는 단자 크기 구멍만 뚫는다
    cut(body, box("usb_slot", BOARD_OFFSET_X - USB_SLOT_W / 2, BOARD_OFFSET_X + USB_SLOT_W / 2,
                  USB_WEB_Y if USB_WEB_T > 0 else DEPTH - WALL - 1, DEPTH + 1,
                  -1 if USB_SLOT_OPEN else USB_SLOT_BOTTOM, USB_Z + USB_SLOT_H / 2))
    if USB_WEB_T > 0:
        cut(body, box("usb_port", BOARD_OFFSET_X - USB_PORT_HW, BOARD_OFFSET_X + USB_PORT_HW,
                      DEPTH - WALL - 1, USB_WEB_Y + 1,
                      -1 if USB_SLOT_OPEN else USB_PORT_BOTTOM, USB_PORT_TOP))
    if USB_MARK_ON == "body":
        marks = usb_mark_boxes(BOARD_OFFSET_X)   # 획끼리 겹치므로 먼저 하나로 합친 뒤 깎는다
        union(marks[0], *marks[1:])
        cut(body, marks[0])
    cleanup(body)
    return body


# ---------------------------------------------------------------------
#  바닥판 (개발보드 받침 포함)
# ---------------------------------------------------------------------
def usb_mark_boxes(bx):
    """본체 뒷벽(또는 바닥판 뒤쪽 턱)의 바깥 면에 새기는 글자 HOST 와 COM. 뒤에서 볼 때 바로 읽히게 좌우를 맞춘다."""
    w, h, t = USB_MARK_W, USB_MARK_H, USB_MARK_STROKE
    wm = w + t + 0.6                   # M 은 획이 셋이라 더 넓다
    m = h / 2
    # 글자마다 (폭, 획 목록). 획: (왼쪽 끝, 오른쪽 끝, 아래, 위). 글자의 왼쪽 아래가 0
    glyphs = {
        "C": (w, [(0, t, 0, h), (0, w, 0, t), (0, w, h - t, h)]),
        "O": (w, [(0, t, 0, h), (w - t, w, 0, h), (0, w, 0, t), (0, w, h - t, h)]),
        "M": (wm, [(0, t, 0, h), (wm - t, wm, 0, h), (0, wm, h - t, h),
                   (wm / 2 - t / 2, wm / 2 + t / 2, h * 0.35, h)]),
        "H": (w, [(0, t, 0, h), (w - t, w, 0, h), (0, w, m - t / 2, m + t / 2)]),
        "S": (w, [(0, w, 0, t), (0, w, m - t / 2, m + t / 2), (0, w, h - t, h),
                  (0, t, m, h), (w - t, w, 0, m)]),
        "T": (w, [(0, w, h - t, h), (w / 2 - t / 2, w / 2 + t / 2, 0, h)]),
    }
    if USB_MARK_ON == "body":
        z0 = USB_Z + USB_SLOT_H / 2 + USB_MARK_RAISE
    else:
        z0 = (USB_SLOT_BOTTOM - h) / 2
    y0, y1 = DEPTH - USB_MARK_DEPTH, DEPTH + 1
    # 뒤에서 볼 때 왼쪽 낱말부터. 두 낱말을 나란히 놓고 전체를 USB 구멍 가운데에 맞춘다
    words = ("HOST", "COM") if USB_HOST_SIDE > 0 else ("COM", "HOST")
    width = lambda word: sum(glyphs[c][0] for c in word) + USB_MARK_GAP * (len(word) - 1)
    s = -(width(words[0]) + USB_MARK_WORD_GAP + width(words[1])) / 2
    out = []
    for word in words:
        for c in word:
            gw, strokes = glyphs[c]
            for i, (s0, s1, a, b) in enumerate(strokes):
                # 뒤에서 보면 +X 가 왼쪽이다
                out.append(box("mark_%s%d" % (c, i), bx - (s + s1), bx - (s + s0), y0, y1, z0 + a, z0 + b))
            s += gw + USB_MARK_GAP
        s += USB_MARK_WORD_GAP - USB_MARK_GAP
    return out


def build_base():
    px = HALF_W - WALL - CLR            # 바닥판 좌우 끝
    py0, py1 = WALL + CLR, DEPTH - WALL - CLR
    base = box("base", -px, px, py0, py1, 0, PLATE_T)

    bx = BOARD_OFFSET_X
    hw_board = BOARD_W / 2 + CLR                 # 보드 옆면 (여유 포함)
    hw_out = hw_board + CRADLE_CHEEK_T           # 옆 기둥 바깥 면
    hw_ped = CRADLE_W / 2
    zb = PLATE_T - EPS                           # 바닥판 속으로 조금 파고들게
    yf = BOARD_Y_FRONT - CLR                     # 보드 앞 끝 (여유 포함)
    yr = BOARD_Y_REAR + CLR                      # 보드 뒤 끝 (여유 포함)
    lip = py1 - yr                               # 뒤쪽 막음벽 두께 (뒷벽까지 남는 자리)
    has_lip = lip >= 0.8                         # 자리가 없으면 본체 뒷벽이 보드 뒤 끝을 막는다
    if not has_lip:
        lip = 0.0
        yr = py1
    cheek_top = BOARD_Z_TOP + 1.5
    if BOARD_FLIPPED:
        # USB 단자가 기판 밑에 있다. 케이블 손잡이가 닿지 않게 뒤쪽 턱을 그 아래로 낮춘다
        lip_top = min(BOARD_SUPPORT_Z, USB_Z - USB_PLUG_H / 2 - 0.5)
        r_ped_end = yr
    else:
        lip_top = BOARD_Z_TOP - 0.3              # USB 단자가 위로 지나가므로 기판 윗면보다 낮게
        r_ped_end = yr + lip

    adds = [
        # 앞쪽: 받침대 + 막음벽 + 옆 기둥
        box("f_ped", bx - hw_ped, bx + hw_ped, yf - CRADLE_STOP_T, BOARD_Y_FRONT + CRADLE_LEDGE,
            zb, BOARD_SUPPORT_Z),
        box("f_stop", bx - hw_out, bx + hw_out, yf - CRADLE_STOP_T, yf, zb, CRADLE_STOP_TOP),
        # 뒤쪽: 받침대 + 낮은 막음벽 + 옆 기둥
        box("r_ped", bx - hw_ped, bx + hw_ped, BOARD_Y_REAR - CRADLE_LEDGE, r_ped_end,
            zb, BOARD_SUPPORT_Z),
    ]
    if has_lip:
        adds.append(box("r_lip", bx - hw_out, bx + hw_out, yr, yr + lip, zb, lip_top))
    usb_keepout = USB_SPACING / 2 + USB_BODY_W / 2 + 1.0   # USB 단자가 차지하는 폭의 절반
    for sx in (-1, 1):
        xa, xb = bx + sx * hw_board, bx + sx * hw_out
        adds.append(box("f_cheek", xa, xb, yf - EPS, BOARD_Y_FRONT + CRADLE_CHEEK_L,
                        zb, CRADLE_STOP_TOP))
        adds.append(box("r_cheek", xa, xb, BOARD_Y_REAR - CRADLE_CHEEK_L, yr + lip, zb, cheek_top))
        if has_lip and usb_keepout < BOARD_W / 2 - 1.0:
            # 보드 뒤쪽 모서리를 막는 턱 (USB 단자 바깥쪽에만)
            adds.append(box("r_corner", bx + sx * usb_keepout, xb, yr, yr + lip,
                            lip_top - EPS, cheek_top))
        if CRADLE_NUB > 0:
            # 걸림턱: 밑면이 45도라 서포트 없이 출력된다
            zn = BOARD_Z_TOP + 0.2
            n = CRADLE_NUB
            pts = [(yf - EPS, zn - EPS), (yf + n, zn + n), (yf - EPS, zn + n)]
            adds.append(prism_x("f_nub", pts, bx + sx * (BOARD_W / 2 - CRADLE_NUB_W),
                                bx + sx * (hw_board + EPS)))
    if USB_SLOT_OPEN and USB_SLOT_BOTTOM > 0.5:
        # 본체 뒷벽의 터진 자리를 USB 구멍 밑까지 채우는 턱. 뒷벽 바깥 면과 나란하다
        hw = USB_SLOT_W / 2 - CLR
        if USB_WEB_T > 0:
            # 바깥쪽: 손잡이 자리 밑. 안쪽: 얇은 벽의 단자 구멍 밑
            adds.append(box("usb_tab", bx - hw, bx + hw, USB_WEB_Y + CLR, DEPTH, 0, USB_SLOT_BOTTOM))
            hwp = USB_PORT_HW - CLR
            adds.append(box("usb_tab_in", bx - hwp, bx + hwp, py1 - EPS, USB_WEB_Y + CLR + EPS,
                            0, USB_PORT_BOTTOM))
        else:
            adds.append(box("usb_tab", bx - hw, bx + hw, py1 - EPS, DEPTH, 0, USB_SLOT_BOTTOM))
    union(base, *adds)
    if USB_MARK_ON == "base" and USB_SLOT_OPEN and USB_SLOT_BOTTOM >= USB_MARK_H + 0.4:
        marks = usb_mark_boxes(bx)       # 획끼리 겹치므로 먼저 하나로 합친 뒤 깎는다
        union(marks[0], *marks[1:])
        cut(base, marks[0])
    if BOARD_FLIPPED and BOARD_ANT_OVERHANG > 0:
        # 모듈의 안테나 부분이 기판 끝보다 튀어나와 있다. 앞쪽 막음벽에 그 폭만큼 홈을 낸다
        hwa = BOARD_MODULE_W / 2 + BOARD_ANT_CLR
        cut(base, box("ant_notch", bx - hwa, bx + hwa, yf - CRADLE_STOP_T - 1, yf + CLR,
                      BOARD_SUPPORT_Z, CRADLE_STOP_TOP + 1))

    # 구멍: 나사 구멍, 나사 머리 자리, 고무발 자리
    holes = []
    for x, y in base_boss_centers():
        holes.append(cyl("screw", BASE_HOLE_D, x, y, -1, PLATE_T + 1))
    cut(base, join("screw_holes", holes))
    recesses = []
    if BASE_HEAD_RECESS > 0:
        recesses += [cyl("head", BASE_HEAD_D, x, y, -1, BASE_HEAD_RECESS)
                     for x, y in base_boss_centers()]
    if FOOT_RECESS > 0:
        recesses += [cyl("foot", FOOT_D, sx * (px - FOOT_INSET_X), y, -1, FOOT_RECESS)
                     for sx in (-1, 1) for y in (py0 + FOOT_INSET_Y, py1 - FOOT_INSET_Y)]
    if recesses:
        cut(base, join("recesses", recesses))
    cleanup(base)
    return base


def ring(name, cx, cy, z0, z1, matrix=None):
    r = cyl(name, DISP_SPACER_D, cx, cy, z0, z1, matrix)
    return cut(r, cyl("ring_hole", DISP_SCREW_D + 0.4, cx, cy, z0 - 1, z1 + 1, matrix))


def build_spacers():
    """화면 나사 머리 밑에 끼우는 고리 (나사 개수만큼, (출력판에 나란히 눕힌 상태). 필요 없으면 None."""
    if DISP_SPACER_T <= 0:
        return None
    step = DISP_SPACER_D + 3.0
    n = len(display_screw_positions())
    rings = [ring("spacer%d" % i, (i - (n - 1) / 2) * step, 0, 0, DISP_SPACER_T) for i in range(n)]
    return join("spacers", rings)


# ---------------------------------------------------------------------
#  검사
# ---------------------------------------------------------------------
def bbox(ob):
    xs, ys, zs = zip(*[v.co for v in ob.data.vertices])
    return (max(xs) - min(xs), max(ys) - min(ys), max(zs) - min(zs))


def check_manifold(ob, expect_pieces=1):
    """물샐틈없는 한 덩어리인지 검사한다. (통과 여부, 설명) 을 돌려준다."""
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    bad_edges = sum(1 for e in bm.edges if not e.is_manifold)
    bad_verts = sum(1 for v in bm.verts if not v.is_manifold)
    flipped = sum(1 for e in bm.edges if e.is_manifold and not e.is_contiguous)
    volume = bm.calc_volume(signed=True)
    # 떨어진 조각 수 세기
    seen, pieces = set(), 0
    for v in bm.verts:
        if v.index in seen:
            continue
        pieces += 1
        stack = [v]
        seen.add(v.index)
        while stack:
            cur = stack.pop()
            for e in cur.link_edges:
                w = e.other_vert(cur)
                if w.index not in seen:
                    seen.add(w.index)
                    stack.append(w)
    nfaces = len(bm.faces)
    bm.free()
    ok = (nfaces > 0 and bad_edges == 0 and bad_verts == 0 and flipped == 0
          and pieces == expect_pieces and volume > 0)
    info = ("면 %d, 틈/겹친 모서리 %d, 이상한 점 %d, 뒤집힌 면 경계 %d, 조각 %d, 부피 %.1f cm3"
            % (nfaces, bad_edges, bad_verts, flipped, pieces, volume / 1000))
    return ok, info


def design_checks():
    """치수끼리 서로 부딪히지 않는지 계산으로 확인한다. 경고 문장 목록을 돌려준다."""
    warn = []
    inv = M_SLOPE.inverted()
    comp_back = W_PCB_BACK - DISP_BACK_COMP        # 화면 뒷면 부품의 가장 낮은 면

    # 1) 개발보드 윗부분이 화면 뒷면에 닿지 않는가
    stop = Vector((0, BOARD_Y_FRONT - CLR - CRADLE_STOP_T, CRADLE_STOP_TOP))
    if BOARD_FLIPPED:
        # 핀이 위를 향한다. 화면이 앞으로 갈수록 낮아지므로 앞쪽(안테나 쪽) 핀 위가 가장 좁다
        first_pin_y = BOARD_Y_FRONT + (BOARD_L - (BOARD_PIN_COUNT - 1) * 2.54) / 2
        def room_above(n):
            y = first_pin_y + (n - 1) * 2.54
            return (comp_back - (inv @ Vector((0, y, BOARD_Z_TOP))).z) / COS
        for n in range(1, BOARD_FIRST_USED_PIN + 1):
            note = "" if n == BOARD_FIRST_USED_PIN else " (비워 둠)"
            print("  개발보드 안테나 쪽 %d번째 핀 위 공간: %.1f mm%s" % (n, room_above(n), note))
        room = room_above(BOARD_FIRST_USED_PIN)
        if room < BOARD_JUMPER_ROOM:
            warn.append("개발보드 %d번째 핀 위 점퍼선 공간이 %.1f mm 로 모자란다 (필요 %.0f). "
                        "더 뒤쪽 핀을 쓰거나 ㄱ자 점퍼를 쓰거나 FRONT_H 를 올려야 한다."
                        % (BOARD_FIRST_USED_PIN, room, BOARD_JUMPER_ROOM))
        pts = [stop, Vector((0, BOARD_Y_FRONT - BOARD_ANT_OVERHANG, BOARD_Z_TOP))]
    else:
        pts = [Vector((0, BOARD_Y_FRONT, BOARD_Z_TOP + BOARD_TOP_COMP)), stop]
    gap = min(comp_back - (inv @ p).z for p in pts)
    print("  화면 뒷면 부품과 개발보드 사이 틈: %.1f mm" % gap)
    if gap < 0.5:
        warn.append("개발보드가 화면 뒷면에 닿는다 (틈 %.1f mm). REAR_H/FRONT_H 를 올리거나 "
                    "BOARD_PIN_CLEARANCE 를 줄여야 한다." % gap)

    # 2) 화면 헤더 뒤로 점퍼선 공간이 충분한가 (가장 낮은 핀에서 바닥판까지, 핀 방향으로)
    low = M_SLOPE @ Vector((0, -DISP_HEADER_LEN / 2, W_PCB_BACK))
    room = (low.z - PLATE_T) / COS
    print("  화면 헤더 뒤 공간 (가장 낮은 핀 기준): %.1f mm (필요 %.0f)" % (room, DISP_HEADER_CLEAR))
    if room < DISP_HEADER_CLEAR:
        warn.append("화면 헤더 뒤 점퍼선 공간이 %.1f mm 로 모자란다." % room)

    # 3) 화면 나사 기둥이 유리와 겹치지 않는가
    gx = DISP_HOLE_DX / 2 - DISP_BOSS_D / 2 - (DISP_GLASS_W / 2 + DISP_POCKET_CLR + abs(DISP_GLASS_DX))
    gy = DISP_HOLE_DY / 2 - DISP_BOSS_D / 2 - (DISP_GLASS_H / 2 + DISP_POCKET_CLR + abs(DISP_GLASS_DY))
    if gx < 0 and gy < 0:
        # 기둥의 유리 쪽은 깎아 낸다. 깎고 나서 나사 구멍과 유리 사이에 남는 벽을 본다
        pilot_r = (DISP_SCREW_D - DISP_PILOT_UNDER) / 2
        wall = max(gx, gy) + DISP_BOSS_D / 2 - pilot_r
        print("  화면 나사 기둥: 유리 쪽을 %.1f mm 깎음, 나사 구멍과 유리 사이 벽 %.2f mm"
              % (-max(gx, gy), wall))
        if wall < 0.8:
            warn.append("화면 나사 구멍과 유리 사이 벽이 %.2f mm 로 얇다." % wall)

    # 4) 화면 기판이 본체 안에 들어가는가
    if DISP_PCB_W + 2 * CLR > BODY_W - 2 * WALL:
        warn.append("화면 기판이 본체 안쪽 폭보다 넓다.")
    top = M_SLOPE @ Vector((0, DISP_PCB_H / 2, W_PCB_BACK))
    if top.z > REAR_H - WALL - 0.5 or top.y > DEPTH - WALL - 0.5:
        warn.append("화면 기판 위쪽이 본체 윗면/뒷벽에 닿는다.")
    bottom = M_SLOPE @ Vector((0, -DISP_PCB_H / 2, W_PCB_FRONT))
    if bottom.y < WALL + 0.5:
        warn.append("화면 기판 아래쪽이 앞벽에 닿는다.")

    # 5) 받침과 핀, 나사 길이
    if not BOARD_FLIPPED and CRADLE_W > BOARD_PIN_PITCH - 2.54 - 1.0:
        warn.append("CRADLE_W 가 넓어 받침대가 핀에 닿는다.")
    if BOARD_Y_FRONT - CLR - CRADLE_STOP_T < WALL + CLR:
        warn.append("개발보드가 길어 앞벽에 닿는다. DEPTH 를 늘려야 한다.")
    if BOARD_FLIPPED and BOARD_Y_FRONT - BOARD_ANT_OVERHANG < WALL + CLR + 0.5:
        warn.append("안테나 돌출부가 앞벽에 닿는다.")
    if USB_WEB_T > 0:
        print("  USB: 단자 구멍 %.1f x %.1f mm, 단자 입구는 얇은 벽 바깥 면에서 %.1f mm 안쪽"
              % (2 * USB_PORT_HW, USB_PORT_TOP - USB_PORT_BOTTOM,
                 USB_WEB_Y - (BOARD_Y_REAR + USB_OVERHANG)))
        if BOARD_Y_REAR + USB_OVERHANG < USB_WEB_Y - 0.6:
            warn.append("USB 단자 입구가 얇은 벽보다 많이 들어가 있어 케이블이 끝까지 안 꽂힐 수 있다.")
    elif DEPTH - WALL - CLR - (BOARD_Y_REAR + CLR) < 0.8:
        warn.append("개발보드 뒤쪽 막음벽이 너무 얇다. BOARD_REAR_GAP 을 늘려야 한다.")
    if DISP_TOP_HOOKS:
        print("  화면 위쪽: 걸이 2개 (폭 %.0f mm, 기판을 %.1f mm 덮음). 화면을 %.1f mm 아래에 내려놓고 위로 밀어 넣는다"
              % (HOOK_W, HOOK_OVERLAP, display_slide()))
    for u, v in display_hole_positions():
        if v > 0 and not DISP_TOP_HOOKS:
            p0 = M_SLOPE @ Vector((u, v, W_PCB_BACK))
            d = (M_SLOPE @ Vector((u, v, W_PCB_BACK - 1))) - p0
            t = (DEPTH - WALL - p0.y) / d.y
            hit = p0 + d * t
            print("  위쪽 화면 나사 (x %.1f): 나사 방향으로 %.0f mm 뒤에서 뒷벽에 닿음, 높이 %.1f mm%s"
                  % (hit.x, t, hit.z, "" if DISP_ACCESS_D > 0 else "  <- 드라이버 구멍 없음"))
    if DISP_SCREW_D > DISP_HOLE_D:
        warn.append("화면 나사가 기판 구멍보다 굵다.")
    depth = DISP_HOLE_DEPTH
    bite = DISP_SCREW_LEN - DISP_SPACER_T - DISP_PCB_T     # 나사가 기둥에 물리는 길이
    print("  화면 나사: 길이 %.0f mm, 구멍 깊이 %.1f mm, 머리 밑 고리 %.1f mm, 기둥에 물리는 길이 %.1f mm"
          % (DISP_SCREW_LEN, depth, DISP_SPACER_T, bite))
    if bite > depth:
        warn.append("화면 나사가 구멍보다 길다.")
    if bite < 3.0:
        warn.append("화면 나사가 기둥에 %.1f mm 만 물린다. 더 긴 나사가 필요하다." % bite)
    return warn


# ---------------------------------------------------------------------
#  STL 저장 (직접 쓴다: 단위 변환 없이 mm 그대로)
# ---------------------------------------------------------------------
def write_stl(ob, path, matrix=None):
    me = ob.data
    me.calc_loop_triangles()
    m = matrix or Matrix.Identity(4)
    co = [m @ v.co for v in me.vertices]
    with open(path, "wb") as f:
        f.write(b"housing.py binary STL, unit = mm".ljust(80, b" "))
        f.write(struct.pack("<I", len(me.loop_triangles)))
        for t in me.loop_triangles:
            a, b, c = (co[i] for i in t.vertices)
            n = (b - a).cross(c - a)
            if n.length > 0:
                n.normalize()
            f.write(struct.pack("<12fH", *n, *a, *b, *c, 0))


def stl_size(path):
    """저장된 STL 을 다시 읽어 삼각형 수와 크기를 돌려준다."""
    with open(path, "rb") as f:
        data = f.read()
    n = struct.unpack_from("<I", data, 80)[0]
    lo, hi = [1e9] * 3, [-1e9] * 3
    for i in range(n):
        vals = struct.unpack_from("<12f", data, 84 + i * 50)
        for k in range(3, 12):
            lo[k % 3] = min(lo[k % 3], vals[k])
            hi[k % 3] = max(hi[k % 3], vals[k])
    return n, tuple(h - l for h, l in zip(hi, lo))


def print_orientation_matrix():
    """경사면이 출력판(Z=0)에 닿도록 본체를 눕히는 변환."""
    rot = Matrix.Rotation(math.pi - SLOPE, 4, "X")
    z_min = (rot @ Vector((0, 0, FRONT_H))).z
    return Matrix.Translation((0, 0, -z_min)) @ rot


# ---------------------------------------------------------------------
#  미리보기 그림
# ---------------------------------------------------------------------
def colored(ob, rgba):
    ob.color = rgba
    return ob


def build_dummies():
    """그림에만 쓰는 화면/개발보드 모형. (화면 쪽 목록, 보드 쪽 목록)"""
    disp = [
        colored(box("d_pcb", -DISP_PCB_W / 2, DISP_PCB_W / 2, -DISP_PCB_H / 2, DISP_PCB_H / 2,
                    W_PCB_BACK, W_PCB_FRONT, M_SLOPE), (0.05, 0.25, 0.12, 1)),
        colored(box("d_glass", DISP_GLASS_DX - DISP_GLASS_W / 2, DISP_GLASS_DX + DISP_GLASS_W / 2,
                    DISP_GLASS_DY - DISP_GLASS_H / 2, DISP_GLASS_DY + DISP_GLASS_H / 2,
                    W_PCB_FRONT, W_GLASS, M_SLOPE), (0.03, 0.03, 0.04, 1)),
        colored(box("d_view", DISP_VIEW_DX - DISP_VIEW_W / 2, DISP_VIEW_DX + DISP_VIEW_W / 2,
                    DISP_VIEW_DY - DISP_VIEW_H / 2, DISP_VIEW_DY + DISP_VIEW_H / 2,
                    W_GLASS, W_GLASS + 0.05, M_SLOPE), (0.15, 0.35, 0.75, 1)),
    ]
    hx = DISP_HEADER_SIDE * (DISP_PCB_W / 2 - 2.5)
    disp.append(colored(box("d_wires", hx - 1.3, hx + 1.3, -DISP_HEADER_LEN / 2, DISP_HEADER_LEN / 2,
                            W_PCB_BACK - DISP_HEADER_CLEAR, W_PCB_BACK, M_SLOPE), (0.85, 0.2, 0.2, 1)))
    bx = BOARD_OFFSET_X
    # 부품(모듈, USB)은 기판의 부품 면 쪽으로, 핀은 그 반대쪽으로 나온다
    comp_z = lambda h: ((BOARD_Z_BOT - h, BOARD_Z_BOT) if BOARD_FLIPPED
                        else (BOARD_Z_TOP, BOARD_Z_TOP + h))
    pin_z = ((BOARD_Z_TOP, BOARD_Z_TOP + BOARD_PIN_LEN) if BOARD_FLIPPED
             else (BOARD_Z_BOT - BOARD_PIN_LEN, BOARD_Z_BOT))
    brd = [
        colored(box("b_pcb", bx - BOARD_W / 2, bx + BOARD_W / 2, BOARD_Y_FRONT, BOARD_Y_REAR,
                    BOARD_Z_BOT, BOARD_Z_TOP), (0.1, 0.15, 0.45, 1)),
        colored(box("b_module", bx - BOARD_MODULE_W / 2, bx + BOARD_MODULE_W / 2, BOARD_Y_FRONT, BOARD_Y_FRONT + 25.5,
                    *comp_z(BOARD_TOP_COMP)), (0.6, 0.6, 0.62, 1)),
    ]
    for sx in (-1, 1):
        ux = bx + sx * USB_SPACING / 2
        brd.append(colored(box("b_usb", ux - USB_BODY_W / 2, ux + USB_BODY_W / 2,
                               BOARD_Y_REAR - 6.3, BOARD_Y_REAR + USB_OVERHANG,
                               *comp_z(2 * USB_CENTER_ABOVE_PCB)), (0.8, 0.8, 0.82, 1)))
        pxc = bx + sx * BOARD_PIN_PITCH / 2
        brd.append(colored(box("b_pins", pxc - 1.27, pxc + 1.27, BOARD_Y_FRONT + 0.5, BOARD_Y_REAR - 0.5,
                               *pin_z), (0.75, 0.6, 0.15, 1)))
    return disp, brd


def build_screws():
    """그림에만 쓰는 나사 모형. (화면 나사 4개, 바닥판 나사 4개)"""
    steel = (0.82, 0.82, 0.85, 1)
    disp_screws, base_screws = [], []
    w_head = W_PCB_BACK - DISP_SPACER_T            # 나사 머리가 닿는 면 (고리 뒷면)
    for i, (u, v) in enumerate(display_screw_positions()):
        parts = [cyl("s", DISP_SCREW_D, u, v, w_head, w_head + DISP_SCREW_LEN, M_SLOPE),
                 cyl("s", DISP_SCREW_D + 2.6, u, v, w_head - 2.0, w_head, M_SLOPE)]
        disp_screws.append(colored(join("s_disp%d" % i, parts), steel))
        if DISP_SPACER_T > 0:
            disp_screws.append(colored(ring("s_ring%d" % i, u, v, w_head, W_PCB_BACK, M_SLOPE),
                                       (0.95, 0.62, 0.25, 1)))
    for i, (x, y) in enumerate(base_boss_centers()):
        parts = [cyl("s", 3.0, x, y, BASE_HEAD_RECESS, 8.0),
                 cyl("s", 5.6, x, y, 0, max(BASE_HEAD_RECESS, 0.1))]
        base_screws.append(colored(join("s_base%d" % i, parts), steel))
    return disp_screws, base_screws


# 분해 배치에서 각 묶음을 옮기는 거리 (mm)
EXPLODE_BOARD = 24.0     # 개발보드를 받침 위로
EXPLODE_DISP = 58.0      # 화면을 위로
EXPLODE_BODY = 150.0     # 본체를 위로
EXPLODE_SCREW = 16.0     # 나사를 구멍에서 빼는 거리


def place(objs, matrix):
    for ob in objs:
        ob.matrix_world = matrix


def place_exploded(body, base, parts):
    """조립 순서가 보이도록 부품을 위아래로 벌려 놓는다."""
    disp, brd, disp_screws, base_screws = parts
    up = lambda z: Matrix.Translation((0, 0, z))
    w_axis = Vector((0, -SIN, COS))                # 경사면 바깥쪽 방향
    place([base], Matrix.Identity(4))
    place(base_screws, up(-EXPLODE_SCREW))
    place(brd, up(EXPLODE_BOARD))
    place(disp, up(EXPLODE_DISP))
    place(disp_screws, Matrix.Translation(-w_axis * EXPLODE_SCREW) @ up(EXPLODE_DISP))
    place([body], up(EXPLODE_BODY))


def place_assembled(body, base, parts):
    place([body, base] + [ob for group in parts for ob in group], Matrix.Identity(4))


def show_only(visible):
    """목록에 있는 물체만 그림에 나오게 한다."""
    names = {ob.name for ob in visible}
    for ob in bpy.context.scene.objects:
        if ob.type == "MESH":
            ob.hide_render = ob.name not in names


def setup_render():
    sc = bpy.context.scene
    sc.render.engine = "BLENDER_WORKBENCH"
    sc.render.resolution_x, sc.render.resolution_y = RENDER_W, RENDER_H
    sc.render.resolution_percentage = 100
    sc.render.image_settings.file_format = "PNG"
    sc.render.film_transparent = False
    sh = sc.display.shading
    sh.light = "STUDIO"
    sh.color_type = "OBJECT"
    sh.show_cavity = True
    sh.show_shadows = False
    sh.show_object_outline = True
    try:
        sc.view_settings.view_transform = "Standard"
    except Exception:
        pass
    world = bpy.data.worlds.new("bg")
    world.color = (0.93, 0.93, 0.93)
    sc.world = world
    cam_data = bpy.data.cameras.new("cam")
    cam_data.clip_start, cam_data.clip_end = 1, 5000
    cam = bpy.data.objects.new("cam", cam_data)
    sc.collection.objects.link(cam)
    sc.camera = cam
    return cam


def render(cam, path, pos, target, lens=60, ortho_scale=None):
    pos, target = Vector(pos), Vector(target)
    cam.location = pos
    cam.rotation_euler = (target - pos).to_track_quat("-Z", "Y").to_euler()
    if ortho_scale:
        cam.data.type = "ORTHO"
        cam.data.ortho_scale = ortho_scale
    else:
        cam.data.type = "PERSP"
        cam.data.lens = lens
    bpy.context.scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
    print("  그림 저장:", path)


def copy_object(ob, name):
    c = bpy.data.objects.new(name, ob.data.copy())
    c.color = ob.color
    bpy.context.scene.collection.objects.link(c)
    return c


def render_previews(body, base, parts):
    cam = setup_render()
    disp, brd, disp_screws, base_screws = parts
    show_only([body, base] + disp + brd)             # 나사 모형은 고정 방법 그림에만 나온다
    center = Vector((0, DEPTH / 2, REAR_H * 0.42))

    # 1) 앞에서, 2) 뒤에서 (조립된 모습)
    render(cam, os.path.join(HERE, "preview-model-front.png"),
           center + Vector((-150, -250, 170)), center)
    render(cam, os.path.join(HERE, "preview-model-rear.png"),
           center + Vector((170, 270, 110)), center)
    usb_at = Vector((BOARD_OFFSET_X, DEPTH, USB_Z))
    render(cam, os.path.join(HERE, "preview-model-usb.png"),
           usb_at + Vector((35, 150, 45)), usb_at + Vector((0, 0, 3)), lens=170)

    # 3) 안쪽: 본체를 뒤집어 놓고 바닥판을 옆에 나란히 둔다 (모형 부품은 숨김)
    for ob in disp + brd:
        ob.hide_render = True
    gap = 12
    flip = Matrix.Translation((-(HALF_W + gap / 2), DEPTH, REAR_H)) @ Matrix.Rotation(math.pi, 4, "X")
    body.matrix_world = flip
    base.matrix_world = Matrix.Translation((HALF_W + gap / 2, 0, 0))
    render(cam, os.path.join(HERE, "preview-model-open.png"),
           Vector((0, -45, 430)), Vector((0, DEPTH * 0.5, 15)), lens=50)
    body.matrix_world = Matrix.Identity(4)
    base.matrix_world = Matrix.Identity(4)

    # 4) 가운데를 자른 옆모습: 화면과 개발보드가 서로 닿지 않는지 눈으로 확인
    cuts = []
    for ob in (body, base):
        c = copy_object(ob, ob.name + "_cut")
        boolean(c, box("half", BOARD_OFFSET_X, 500, -500, 500, -500, 500), "INTERSECT")
        ob.hide_render = True
        cuts.append(c)
    for ob in disp + brd:
        ob.hide_render = ob.name.startswith("d_wires")   # 점퍼선 자리는 옆모습에서 헷갈리므로 숨김
    mid = Vector((0, DEPTH / 2, REAR_H / 2))
    render(cam, os.path.join(HERE, "preview-model-section.png"),
           mid + Vector((-400, 0, 0)), mid, ortho_scale=max(DEPTH, REAR_H) * 1.45)
    for c in cuts:
        bpy.data.meshes.remove(c.data)

    if not (disp and brd):
        show_only([body, base])
        return
    wires = [ob for ob in disp if ob.name.startswith("d_wires")]
    screen = [ob for ob in disp if ob not in wires]

    # 5) 분해도: 아래부터 바닥판 나사, 바닥판, 개발보드, 화면 나사, 화면, 본체
    place_exploded(body, base, parts)
    show_only([body, base] + screen + brd + disp_screws + base_screws)
    mid = Vector((0, DEPTH / 2, (EXPLODE_BODY + REAR_H - EXPLODE_SCREW) / 2))
    render(cam, os.path.join(HERE, "preview-model-exploded.png"),
           mid + Vector((400, 460, 190)), mid, lens=50)
    place_assembled(body, base, parts)

    # 6) 개발보드 고정: 본체를 벗기고 바닥판과 보드만
    show_only([base] + brd)
    look = Vector((BOARD_OFFSET_X, (BOARD_Y_FRONT + BOARD_Y_REAR) / 2, BOARD_Z_BOT * 0.6))
    render(cam, os.path.join(HERE, "preview-model-board.png"),
           look + Vector((130, 150, 110)), look, lens=50)

    # 7) 화면 고정: 본체를 뒤집어 안쪽에서 본 모습 (화면 기판 뒷면과 나사 4개)
    flip = Matrix.Translation((0, DEPTH, REAR_H)) @ Matrix.Rotation(math.pi, 4, "X")
    place([body] + disp + disp_screws, flip)
    show_only([body] + screen + disp_screws)
    render(cam, os.path.join(HERE, "preview-model-display.png"),
           Vector((0, -40, 300)), Vector((0, DEPTH * 0.45, 20)), lens=50)
    place_assembled(body, base, parts)

    # 8) 출력 자세: 본체를 경사면이 출력판에 닿게 눕힌 모습
    m = print_orientation_matrix()
    place([body], m)
    show_only([body])
    pts = [m @ v.co for v in body.data.vertices]
    look = sum(pts, Vector()) / len(pts)
    render(cam, os.path.join(HERE, "preview-model-print.png"),
           look + Vector((210, -260, 190)), look, lens=50)
    place_assembled(body, base, parts)
    show_only([body, base] + disp + brd + disp_screws + base_screws)


# ---------------------------------------------------------------------
#  실행
# ---------------------------------------------------------------------
def clear_scene():
    for coll in (bpy.data.objects, bpy.data.meshes, bpy.data.cameras, bpy.data.lights,
                 bpy.data.materials, bpy.data.worlds):
        for item in list(coll):
            coll.remove(item)
    us = bpy.context.scene.unit_settings
    us.system = "METRIC"
    us.scale_length = 0.001          # Blender 단위 1 = 1 mm
    us.length_unit = "MILLIMETERS"


def color_viewports():
    """창으로 열었을 때 부품이 색으로 구분되게 한다."""
    try:
        for window in bpy.context.window_manager.windows:
            for area in window.screen.areas:
                if area.type == "VIEW_3D":
                    area.spaces.active.shading.color_type = "OBJECT"
    except Exception as e:
        print("  화면 색 설정을 건너뜀:", e)


def main():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    do_render = "--no-render" not in args
    do_explode = "--explode" in args      # 창으로 열 때 부품을 벌려 놓는다

    clear_scene()
    print("\n===== 하우징 만들기 =====")
    print("경사각 %.1f 도, 경사면 길이 %.1f mm" % (math.degrees(SLOPE), math.hypot(RUN, RISE)))
    body = colored(build_body(), (0.78, 0.80, 0.84, 1))
    base = colored(build_base(), (0.95, 0.62, 0.25, 1))

    print("\n----- 치수 검사 -----")
    warnings = design_checks()
    for w in warnings:
        print("  경고:", w)
    if not warnings:
        print("  치수 경고 없음")

    print("\n----- 메시 검사 -----")
    all_ok = True
    spacers = build_spacers()
    if spacers:
        colored(spacers, (0.95, 0.62, 0.25, 1))
    for ob in (body, base, spacers):
        if ob is None:
            continue
        ok, info = check_manifold(ob, len(display_screw_positions()) if ob is spacers else 1)
        all_ok = all_ok and ok
        print("%s  %-4s  크기 %.2f x %.2f x %.2f mm  (%s)"
              % ("PASS" if ok else "FAIL", ob.name, *bbox(ob), info))

    print("\n----- STL 저장 -----")
    os.makedirs(OUT_DIR, exist_ok=True)
    jobs = [(body, print_orientation_matrix() if EXPORT_BODY_PRINT_ORIENTATION else None),
            (base, None)] + ([(spacers, None)] if spacers else [])
    for ob, m in jobs:
        path = os.path.join(OUT_DIR, ob.name + ".stl")
        write_stl(ob, path, m)
        n, size = stl_size(path)
        note = " (경사면을 바닥에 눕힌 출력 자세)" if m is not None else ""
        print("  %s: 삼각형 %d, 파일 안 크기 %.2f x %.2f x %.2f mm%s" % (path, n, *size, note))

    if spacers:
        spacers.hide_render = True                 # 출력용 묶음. 그림에는 제자리에 놓인 모형이 나온다
        spacers.hide_viewport = True
    parts = ([], [], [], [])
    if SHOW_DUMMY_PARTS and (do_render or do_explode or not bpy.app.background):
        parts = build_dummies() + build_screws()
    if do_render:
        print("\n----- 미리보기 그림 -----")
        render_previews(body, base, parts)
    if do_explode:
        place_exploded(body, base, parts)
    if not bpy.app.background:
        color_viewports()

    print("\n결과:", "모두 PASS" if all_ok else "FAIL 있음", "/ 치수 경고 %d개" % len(warnings))
    if bpy.app.background and not all_ok:
        sys.exit(1)


main()
