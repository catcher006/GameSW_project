from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "hunted"))
from simulation import BEACON, HOME, Hunt, path, visible


class HunterTests(unittest.TestCase):
    def travel(self, game, goal, run=False):
        for nxt in path(game.player, goal):
            game.move((nxt[0]-game.player[0], nxt[1]-game.player[1]), run)
            for _ in range(4 if run else 8):
                game.tick(1/30)
            if game.status != "playing":
                return

    def test_two_outings(self):
        for outing, ending in [(1,"returned"), (2,"won")]:
            game = Hunt(outing)
            if outing == 2:
                game.signal()
                self.assertEqual((game.mode, game.target), ("decoy", BEACON))
            self.travel(game, game.item)
            game.interact()
            self.assertTrue(game.carrying)
            self.travel(game, HOME)
            game.interact()
            self.assertEqual(game.status, ending)

    def test_running_route_can_get_you_caught(self):
        game = Hunt()
        self.travel(game, game.item, True)
        self.travel(game, HOME, True)
        self.assertEqual(game.status, "caught")

    def test_vision_occlusion_and_search(self):
        self.assertTrue(visible((21,7),(0,-1),(21,4)))
        self.assertFalse(visible((20,7),(0,-1),(20,4)))
        game = Hunt()
        game.hunter = game.target = (18,5)
        game.mode = "listen"
        game.tick(2)
        self.assertEqual((game.mode, game.target), ("exit",(17,5)))

    def test_signal_requires_breaking_sight_and_is_single_use(self):
        game = Hunt(2)
        game.player = (14,7)
        game.signal()
        self.assertFalse(game.signal_used)
        game.player = HOME
        game.signal()
        game.mode = "patrol"
        game.signal()
        self.assertEqual(game.mode,"patrol")


if __name__ == "__main__":
    unittest.main()
