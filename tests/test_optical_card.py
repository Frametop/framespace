"""A synthetic measurement must also survive the application protocol and stereo renderer."""
import socket
import unittest

import optical_card
import test_space_apps as apps


class CardTest(apps.SpaceAppsTest):
    SIZE = 896
    test_an_app_shows_in_both_eyes_and_goes_with_it = None
    test_refused_commands_draw_nothing = None

    def test_stereo_card(self):
        with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as client:
            optical_card.show(client, self.apps)
            # The only commit is the chart. The initial empty PNG can sit
            # in the queue while the large stereo image is still encoding.
            self.drawn.wait(lambda line: line.startswith('drew ') and int(line.split()[1]) > 0)
            image = apps.read_png(self.picture)
            for eye in (0, 1):
                sample = optical_card.measure(image, eye)
                self.assertGreater(sample['modulation']['20'], sample['modulation']['90'])
                self.assertGreater(sample['modulation']['54'], .1)


if __name__ == '__main__':
    unittest.main()
