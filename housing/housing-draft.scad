// ESP32-S3 블루투스 키보드 어댑터 하우징 (초안)
// 형태: 책상 위에 놓는 쐐기형 스탠드. 경사면에 3.5인치 터치 화면, 뒷면에 USB 구멍.
// 주의: 아래 치수는 모두 임시값이다. 부품이 도착하면 자로 재서 고친다.

/* ---------- 부품 치수 (임시값, 실측 후 수정) ---------- */
scr_pcb_w   = 98;    // 화면 모듈 기판 가로
scr_pcb_h   = 56;    // 화면 모듈 기판 세로
view_w      = 74;    // 화면에서 실제로 보이는 부분 가로
view_h      = 50;    // 화면에서 실제로 보이는 부분 세로
scr_hole_dx = 92;    // 화면 기판 나사 구멍 간격 가로
scr_hole_dy = 50;    // 화면 기판 나사 구멍 간격 세로

brd_w       = 28;    // 개발보드 폭
brd_l       = 57;    // 개발보드 길이
brd_hole_dx = 23;    // 개발보드 나사 구멍 간격 (폭 방향)
brd_hole_dy = 52;    // 개발보드 나사 구멍 간격 (길이 방향)

usb_slot_w  = 32;    // 뒷면 USB 구멍 폭 (USB-C 2개가 나란히 들어갈 폭)
usb_slot_h  = 9;     // 뒷면 USB 구멍 높이
usb_slot_z  = 9;     // 바닥에서 USB 구멍 아래쪽까지 높이

/* ---------- 하우징 치수 ---------- */
wall    = 2.4;                    // 벽 두께
body_w  = scr_pcb_w + 2*wall + 8; // 전체 폭
depth   = 80;                     // 앞뒤 길이
front_h = 18;                     // 앞쪽 높이
rear_h  = 58;                     // 뒤쪽 높이
top_d   = 15;                     // 뒤쪽 윗면 평평한 부분 길이
plate_t = 2.4;                    // 바닥판 두께
post_h  = 6;                      // 개발보드 받침 기둥 높이

run   = depth - top_d;            // 경사면의 수평 길이
rise  = rear_h - front_h;         // 경사면의 높이 차
slope = atan(rise / run);         // 경사각 (약 32도)

$fn = 32;

/* ---------- 옆에서 본 단면 ---------- */
module profile() {
    polygon([[0, 0], [depth, 0], [depth, rear_h], [run, rear_h], [0, front_h]]);
}

// 2D 단면을 폭 방향(X)으로 밀어내 입체로 만든다. Y = 앞뒤, Z = 높이.
module extrude_x(w) {
    rotate([90, 0, 90]) linear_extrude(w) children();
}

/* ---------- 본체 (바닥이 뚫린 껍데기) ---------- */
module shell() {
    difference() {
        extrude_x(body_w) profile();

        // 속 비우기 (바닥은 뚫어 둔다)
        translate([wall, 0, 0]) extrude_x(body_w - 2*wall) union() {
            offset(delta = -wall) profile();
            translate([0, -wall - 1]) offset(delta = -wall) profile();
        }

        // 경사면: 화면 창과 나사 구멍
        translate([body_w/2, run/2, front_h + rise/2]) rotate([slope, 0, 0]) {
            cube([view_w, view_h, 30], center = true);
            for (sx = [-1, 1], sy = [-1, 1])
                translate([sx*scr_hole_dx/2, sy*scr_hole_dy/2, 0])
                    cylinder(d = 3.2, h = 30, center = true);
        }

        // 뒷면: USB 구멍
        translate([body_w/2 - usb_slot_w/2, depth - wall - 1, usb_slot_z])
            cube([usb_slot_w, wall + 2, usb_slot_h]);
    }
}

/* ---------- 바닥판 고정용 나사 기둥 (본체 안쪽 네 귀퉁이) ---------- */
boss_pts = [
    [wall + 3,          wall + 3.5],
    [body_w - wall - 3, wall + 3.5],
    [wall + 3,          depth - wall - 3.5],
    [body_w - wall - 3, depth - wall - 3.5]
];

module bosses() {
    for (p = boss_pts)
        translate([p[0], p[1], plate_t]) difference() {
            cylinder(d = 7, h = 8);
            translate([0, 0, -0.5]) cylinder(d = 2.6, h = 9);   // M3 나사가 직접 물리는 구멍
        }
}

/* ---------- 바닥판 (개발보드 받침 기둥 포함) ---------- */
module base_plate() {
    inner_w = body_w - 2*wall - 0.4;
    inner_d = depth - 2*wall - 0.4;
    difference() {
        cube([inner_w, inner_d, plate_t]);
        // 본체 나사 기둥과 맞는 구멍 (M3 나사가 지나감)
        for (p = boss_pts)
            translate([p[0] - wall - 0.2, p[1] - wall - 0.2, -0.5])
                cylinder(d = 3.4, h = plate_t + 1);
    }

    // 개발보드는 USB 포트가 뒷면을 향하도록 뒤쪽에 붙여 놓는다
    bx = inner_w/2;
    by = inner_d - brd_l/2 - 1;
    for (sx = [-1, 1], sy = [-1, 1])
        translate([bx + sx*brd_hole_dx/2, by + sy*brd_hole_dy/2, plate_t])
            difference() {
                cylinder(d = 6, h = post_h);
                cylinder(d = 2.6, h = post_h + 1);   // M3 나사가 직접 물리는 구멍
            }
}

/* ---------- 배치 ---------- */
// 출력 방향(Bambu Lab P1S, PLA): 본체는 화면이 붙는 경사면을 출력판에 눕혀서 뽑는다.
shell();
bosses();
translate([wall + 0.2, wall + 0.2, -20]) base_plate();   // 보기 쉽게 아래로 띄워 둠
