"""Small real-time stealth game. The simulation uses only tile positions and game time."""
from collections import deque

WIDTH, HEIGHT = 25, 15
HOME = (2, 12)
MEDICINE = (21, 3)
BATTERY = (19, 11)
BEACON = (3, 3)
PHARMACY_DOORS = ((17, 5), (21, 6))
PATROL = ((12, 7), (21, 7), (21, 5), (17, 5), (17, 7), (8, 7))
DIRECTIONS = ((0, -1), (1, 0), (0, 1), (-1, 0))
WALLS = set()


def block(x1, y1, x2, y2):
    for x in range(x1, x2 + 1):
        for y in range(y1, y2 + 1):
            WALLS.add((x, y))


block(0, 0, WIDTH - 1, 0)
block(0, HEIGHT - 1, WIDTH - 1, HEIGHT - 1)
block(0, 0, 0, HEIGHT - 1)
block(WIDTH - 1, 0, WIDTH - 1, HEIGHT - 1)
block(1, 5, 5, 5)
block(6, 1, 7, 3)
block(9, 2, 14, 5)
block(17, 1, 17, 4)
block(17, 6, 20, 6)
block(22, 6, 23, 6)
block(2, 9, 5, 9)
block(6, 10, 6, 12)
block(9, 9, 12, 11)
block(15, 10, 16, 13)
block(20, 9, 23, 9)
GLASS = {(16, 5), (18, 5), (21, 7), (8, 10), (19, 10)}


def neighbors(pos):
    x, y = pos
    for dx, dy in DIRECTIONS:
        cell = x + dx, y + dy
        if cell not in WALLS:
            yield cell


def path(start, goal):
    queue = deque([start])
    parent = {start: None}
    while queue:
        here = queue.popleft()
        if here == goal:
            route = []
            while here != start:
                route.append(here)
                here = parent[here]
            return route[::-1]
        for cell in neighbors(here):
            if cell not in parent:
                parent[cell] = here
                queue.append(cell)
    return []


def distance(a, b):
    return abs(a[0] - b[0]) + abs(a[1] - b[1])


def visible(origin, facing, cell):
    dx, dy = cell[0] - origin[0], cell[1] - origin[1]
    forward = dx * facing[0] + dy * facing[1]
    side = abs(dx * facing[1] - dy * facing[0])
    if forward < 1 or forward > 6 or side > forward * .75 or cell in WALLS:
        return False
    steps = max(abs(dx), abs(dy)) * 4
    for i in range(1, steps):
        p = int(origin[0] + .5 + dx * i / steps), int(origin[1] + .5 + dy * i / steps)
        if p in WALLS:
            return False
    return True


class Hunt:
    def __init__(self, outing=1):
        self.outing = outing
        self.player = HOME
        self.hunter = PATROL[0]
        self.heading = (1, 0)
        self.patrol_index = 1
        self.mode = "patrol"
        self.target = PATROL[1]
        self.wait = 0
        self.player_delay = 0.
        self.hunter_delay = 1.2
        self.alert = 0.
        self.carrying = False
        self.signal_used = False
        self.status = "playing"
        self.noise_cell = None
        self.noise_time = 0.
        self.message = "약국 선반에서 붕대를 찾아 돌아오세요." if outing == 1 else "전지를 회수하세요. C로 표지기의 가짜 목격 신호를 한 번 보낼 수 있습니다."

    @property
    def item(self):
        return MEDICINE if self.outing == 1 else BATTERY

    def sees_player(self):
        return visible(self.hunter, self.heading, self.player)

    def move(self, direction, running=False):
        if self.status != "playing" or self.player_delay > 0 or direction not in DIRECTIONS:
            return
        next_cell = self.player[0] + direction[0], self.player[1] + direction[1]
        if next_cell in WALLS:
            return
        self.player = next_cell
        self.player_delay = .12 if running else .24
        if self.player == self.hunter:
            self.status = "caught"
            return
        glass = self.player in GLASS
        if glass or running:
            self.noise_cell, self.noise_time = self.player, .8
            if distance(self.player, self.hunter) <= (10 if glass else 5) and self.mode != "chase":
                self.mode, self.target, self.wait = "listen", self.player, 0
                self.message = "유리가 깨졌다. 수색기가 소리 쪽으로 돌았다." if glass else "빠른 발소리에 수색기가 반응했다."

    def interact(self):
        if self.status != "playing":
            return
        if self.player == self.item and not self.carrying:
            self.carrying = True
            self.message = "붕대를 챙겼다. 은신처에서 E로 귀환하세요." if self.outing == 1 else "전지를 챙겼다. 은신처로 돌아가세요."
        elif self.player == HOME and self.carrying:
            if self.outing == 2 and not self.signal_used:
                self.message = "전지를 확보했다. C로 표지기를 작동해 수색 구역을 바꾼 뒤 E로 귀환하세요."
            else:
                self.status = "returned" if self.outing == 1 else "won"
        else:
            self.message = "물품이나 은신처가 표시된 칸에 서서 E를 누르세요."

    def signal(self):
        if self.status != "playing" or self.outing != 2 or self.signal_used:
            return
        if self.sees_player() or self.player == self.hunter:
            self.message = "직접 보이는 목표가 우선이다. 시야에서 벗어나 신호를 보내세요."
            return
        self.signal_used = True
        self.mode, self.target, self.wait = "decoy", BEACON, 0
        self.alert = 0.
        self.noise_cell, self.noise_time = BEACON, 1.4
        self.message = "표지기 신호 수락. 수색기가 북서쪽 확인 지점으로 이동한다."

    def tick(self, dt):
        if self.status != "playing":
            return
        self.player_delay = max(0., self.player_delay - dt)
        self.noise_time = max(0., self.noise_time - dt)
        seen = self.sees_player()
        self.alert = max(0., min(1., self.alert + dt * (2.1 if seen else -1.5)))
        if seen and (self.alert >= .99 or self.mode == "chase"):
            self.mode, self.target, self.wait = "chase", self.player, 0
        self.hunter_delay -= dt
        if self.hunter_delay > 0:
            return
        self.hunter_delay = .29 if self.mode == "chase" else .55
        if self.hunter == self.target:
            if self.mode in ("listen", "chase"):
                # Search a likely exit from the last known position, not the hidden player's position.
                self.mode = "exit"
                self.target = min(PHARMACY_DOORS, key=lambda p: distance(p, self.target)) if self.target[0] >= 16 and self.target[1] <= 7 else self.target
                self.message = "수색기가 마지막 흔적 주변의 퇴로를 확인한다."
            elif self.mode != "patrol" and self.wait < 4:
                self.heading = DIRECTIONS[(DIRECTIONS.index(self.heading) + 1) % 4]
                self.wait += 1
                return
            else:
                if self.mode == "patrol":
                    self.patrol_index = (self.patrol_index + 1) % len(PATROL)
                self.mode, self.target = "patrol", PATROL[self.patrol_index]
        route = path(self.hunter, self.target)
        if route:
            nxt = route[0]
            self.heading = nxt[0] - self.hunter[0], nxt[1] - self.hunter[1]
            self.hunter = nxt
            if self.player == self.hunter:
                self.status = "caught"
