"""Windows desktop entry point for the standalone hunter prototype."""
import math
import time
from pathlib import Path
import winsound
import tkinter as tk

from simulation import BATTERY, BEACON, GLASS, HEIGHT, HOME, MEDICINE, WALLS, WIDTH, Hunt, visible

TILE = 30
OX, OY = 22, 87
MINT, AMBER, RED = "#8de1cb", "#f8c87e", "#ff7267"
WHITE, MUTED = "#e0e9e3", "#93a5a5"
KEYS = {"w": (0, -1), "up": (0, -1), "a": (-1, 0), "left": (-1, 0),
        "s": (0, 1), "down": (0, 1), "d": (1, 0), "right": (1, 0)}
MODES = {"patrol": "순찰", "listen": "소리 조사", "exit": "퇴로 수색", "chase": "추적", "decoy": "거짓 신호 조사"}


class Street:
    def __init__(self, root):
        self.root = root
        root.title("잔향  /  AI 수색 구역")
        root.resizable(False, False)
        self.canvas = tk.Canvas(root, width=1010, height=635, bg="#10191c", highlightthickness=0)
        self.canvas.pack()
        self.game = Hunt()
        self.overlay = "intro"
        self.keys = []
        self.held = set()
        self.muted = False
        self.last = time.monotonic()
        root.bind("<KeyPress>", self.press)
        root.bind("<KeyRelease>", self.release)
        root.bind("<FocusOut>", self.blur)
        self.draw_static()
        self.update()

    def text(self, x, y, value, size=10, color=WHITE, bold=False, width=0, tag="hud"):
        self.canvas.create_text(x, y, text=value, anchor="nw", fill=color, width=width,
                                font=("Malgun Gothic", size, "bold" if bold else "normal"), tags=tag)

    def press(self, event):
        key = event.keysym.lower()
        if key in self.held:
            return
        self.held.add(key)
        if key == "m":
            self.muted = not self.muted
            if self.muted:
                winsound.PlaySound(None, 0)
            return
        if key in ("return", "kp_enter"):
            if self.overlay:
                self.overlay = ""
            elif self.game.status != "playing":
                outing = {"caught": self.game.outing, "returned": 2, "won": 1}[self.game.status]
                self.game = Hunt(outing)
            self.keys.clear()
        elif key == "escape" and self.game.status == "playing" and self.overlay != "intro":
            self.overlay = "" if self.overlay else "paused"
            self.keys.clear()
        elif not self.overlay:
            if key in KEYS:
                self.keys.append(key)
            elif key == "e":
                self.game.interact()
            elif key == "c":
                used = self.game.signal_used
                self.game.signal()
                if not used and self.game.signal_used:
                    self.sound("relay")

    def release(self, event):
        key = event.keysym.lower()
        self.held.discard(key)
        if key in self.keys:
            self.keys.remove(key)

    def blur(self, _):
        self.keys.clear()
        self.held.clear()
        if not self.overlay and self.game.status == "playing":
            self.overlay = "paused"

    def sound(self, cue):
        if not self.muted:
            try:
                winsound.PlaySound(str(Path(__file__).parent / "audio" / (cue + ".wav")),
                                   winsound.SND_FILENAME | winsound.SND_ASYNC | winsound.SND_NODEFAULT)
            except RuntimeError:
                pass  # Visual indicators also carry every cue.

    def update(self):
        now = time.monotonic()
        dt, self.last = min(now - self.last, .08), now
        if not self.overlay:
            old_hunter, old_player, old_mode = self.game.hunter, self.game.player, self.game.mode
            if self.keys:
                self.game.move(KEYS[self.keys[-1]], bool(self.held & {"shift_l", "shift_r"}))
            self.game.tick(dt)
            px, py = self.game.player
            hx, hy = self.game.hunter
            if self.game.mode == "chase" and old_mode != "chase":
                self.sound("alarm")
            elif self.game.player != old_player and self.game.player in GLASS:
                self.sound("glass")
            elif self.game.hunter != old_hunter and abs(px-hx) + abs(py-hy) <= 6:
                self.sound("step")
        self.draw()
        self.root.after(33, self.update)

    @staticmethod
    def center(p):
        return OX + TILE * p[0] + TILE // 2, OY + TILE * p[1] + TILE // 2

    def draw_static(self):
        c = self.canvas
        c.create_rectangle(0, 0, 1010, 65, fill="#162326", outline="")
        self.text(22, 9, "잔 향", 24, MINT, True, tag="base")
        self.text(129, 24, "폐쇄 시가지   /   야간 이동", 12, WHITE, tag="base")
        for y in range(HEIGHT):
            for x in range(WIDTH):
                px, py = OX + x*TILE, OY + y*TILE
                if (x, y) in WALLS:
                    c.create_rectangle(px, py, px+TILE, py+TILE, fill="#334448", outline="#28373b")
                    c.create_line(px+1, py+2, px+29, py+2, fill="#536367")
                    if (x*7+y) % 4 == 0:
                        for d in (9, 13, 17):
                            c.create_line(px+7, py+d, px+23, py+d, fill="#243338")
                else:
                    floor = ["#1b282d", "#1d2a2e", "#1c292e"][(x*3+y*7)%3]
                    c.create_rectangle(px, py, px+TILE, py+TILE, fill=floor, outline="#1a2428")
                    if y == 7 and x % 2 == 0:
                        c.create_line(px+7, py+16, px+23, py+16, fill="#627071", width=2)
                    if (x,y) in GLASS:
                        for dx,dy in [(-4,2),(5,-3),(-1,6)]:
                            c.create_polygon(px+15+dx,py+12+dy,px+19+dx,py+14+dy,px+13+dx,py+16+dy,fill="#9bb9c3")
        for p, label in [((19,1),"야간 약국"),((2,10),"은신처"),((18,13),"전지 보관소")]:
            x,y=self.center(p)
            self.text(x-12,y-8,label,9,MUTED,True,tag="base")
        c.create_rectangle(792,87,992,537,fill="#162326",outline="#304247")
        self.text(810,103,"현장 수신기",14,WHITE,True,tag="base")
        for y in [147,277,412]:
            c.create_line(808,y,976,y,fill="#36474b")
        self.text(810,161,"현재 목표",10,MINT,True,tag="base")
        self.text(810,291,"수색기 상태",10,AMBER,True,tag="base")
        self.text(810,426,"조작",10,MINT,True,tag="base")
        self.text(810,451,"WASD / 방향키   이동\nShift   달리기 (소음)\nE   확보·귀환    C   신호\nEsc   일시정지    M   음소거",9,WHITE,tag="base")

    def draw(self):
        c,g=self.canvas,self.game
        c.delete("hud")
        for y in range(max(1,g.hunter[1]-6),min(HEIGHT-1,g.hunter[1]+7)):
            for x in range(max(1,g.hunter[0]-6),min(WIDTH-1,g.hunter[0]+7)):
                if visible(g.hunter,g.heading,(x,y)):
                    px,py=OX+x*TILE,OY+y*TILE
                    c.create_rectangle(px+1,py+1,px+29,py+29,fill=RED if g.mode=="chase" else AMBER,stipple="gray25",outline="",tags="hud")
        for p,color,symbol in [(HOME,MINT,"⌂"),(BEACON,"#92a9bf","⌁"),(g.item,AMBER,"+" if g.outing==1 else "Ⅱ")]:
            if p==g.item and g.carrying: continue
            x,y=self.center(p)
            c.create_rectangle(x-10,y-10,x+10,y+10,outline=color,width=2,tags="hud")
            c.create_text(x,y,text=symbol,fill=color,font=("Arial",15,"bold"),tags="hud")
        if g.noise_time>0:
            x,y=self.center(g.noise_cell)
            r=12+int(6*math.sin(g.noise_time*8))
            c.create_oval(x-r,y-r,x+r,y+r,outline=AMBER,width=2,tags="hud")
        x,y=self.center(g.hunter)
        for dx in (-8,8):
            for dy in (-6,6):
                c.create_line(x+dx,y+dy,x+dx*1.6,y+dy*1.6,fill="#bac5bd",width=3,tags="hud")
        c.create_polygon(x,y-13,x+12,y-3,x+9,y+9,x-9,y+9,x-12,y-3,fill="#485659",outline=RED,width=2,tags="hud")
        dx,dy=g.heading
        c.create_oval(x+dx*8-3,y+dy*8-3,x+dx*8+3,y+dy*8+3,fill=RED,outline="",tags="hud")
        x,y=self.center(g.player)
        c.create_oval(x-7,y+2,x+7,y+11,fill="#0c171a",outline="",tags="hud")
        c.create_polygon(x-7,y+7,x-5,y-3,x+4,y-4,x+7,y+7,fill="#60998c",outline=MINT,tags="hud")
        c.create_oval(x-4,y-10,x+4,y-2,fill="#d2e6dc",outline="",tags="hud")
        self.text(812,22,f"외출   {g.outing} / 2",13,AMBER,True)
        task=("은신처 ⌂ 에서 E로 귀환" if g.carrying else ("약국의 + 에서 E로 붕대 확보" if g.outing==1 else "보관소의 Ⅱ 에서 E로 전지 확보"))
        self.text(810,187,task,13,WHITE,True,161)
        if g.outing==2:
            self.text(810,246,"기만 신호  "+("사용함" if g.signal_used else "1회 가능"),10,MINT)
        self.text(810,318,MODES[g.mode],15,RED if g.mode=="chase" else WHITE,True)
        self.text(810,353,"시각 식별",9,MUTED)
        c.create_rectangle(810,379,971,386,fill="#304145",outline="",tags="hud")
        c.create_rectangle(810,379,810+161*g.alert,386,fill=RED,outline="",tags="hud")
        self.text(25,554,g.message,13,WHITE,True,945)
        self.text(25,602,"청록 인물  생존자     /     붉은 기체  수색기     /     황색 빛  감지 범위     /     파편  소음 발생",10,MUTED)
        overlays={
            "intro":("첫 외출","약국에서 붕대를 챙겨 은신처로 돌아오세요. 벽 뒤에서는 탐색광이 닿지 않습니다. 유리 위를 밟으면 놈이 소리를 듣습니다.","Enter   거리로 나가기"),
            "paused":("숨 고르기","시간이 멈췄습니다.","Enter   계속하기"),
            "caught":("발견됐다","수색기가 마지막 흔적을 확인하러 옵니다. 벽으로 시야를 끊고 자리를 옮기세요.","Enter   이번 외출 다시 시도"),
            "returned":("첫 귀환","붕대를 확보했다. 은신처 수신기에 수색기의 확인 신호가 잡힌다. 다음 외출에는 C로 북서쪽 표지기에 거짓 목격 신호를 한 번 보낼 수 있다.","Enter   두 번째 외출"),
            "won":("두 번째 귀환","전지를 꽂자 은신처의 불이 돌아왔다. 오늘은 우리가 먼저 집에 도착했다.","Enter   처음부터 플레이")}
        key=self.overlay or g.status
        if key in overlays:
            title,body,action=overlays[key]
            c.create_rectangle(22,87,991,537,fill="#0b1215",stipple="gray50",outline="",tags="hud")
            c.create_rectangle(195,192,806,433,fill="#18272b",outline="#718c88",width=2,tags="hud")
            self.text(228,217,title,25,MINT,True)
            self.text(230,282,body,13,WHITE,width=535)
            self.text(230,383,action,12,AMBER,True)


if __name__ == "__main__":
    window=tk.Tk()
    Street(window)
    window.mainloop()

