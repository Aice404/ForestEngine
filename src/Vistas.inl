// World coordinates are measured in screen heights, with a 100-unit canvas.
inline void Scene::buildVista() {
    const bool sea = wallpaper == 1, north = wallpaper == 3;
    const double sun = sea ? 38 : -12;
    for (int x = 0; x < columns; ++x) {
        double a = (x - columns * .5) * 56.25 / rows;
        for (int y = 0; y < rows * .67; ++y) {
            double b = y * 100. / rows;
            double radius = hypot(a - sun, b - (sea ? 26 : 32));
            if (!north && radius < (sea ? 10 : 15)) {
                drawCell(x, y, pick("8@#%M"), sea ? 0xf94e40 : b < 29 ? 0xffdb83 : 0xff7951);
            } else if (b < 32 && randomIndex(70) == 0) {
                stars.push_back({x, y, pick("..+*")});
            }
            if (sea) {
                double slope = abs(a - 20);
                double ridge = 44 + std::max(0., slope - 2) * .73 + .6 * sin(a * .7);
                if (b > ridge) {
                    drawCell(x, y, pick("/\\M%#"),
                             b < 50 + sin(a) + sin(a * .41) * 2 ? 0xfff6d8
                             : a < 20                           ? 0x346b96
                                                                : 0x19437b);
                }
            } else {
                for (int i = 0; i < 3; i++) {
                    double distance = abs(a - (i == 0 ? 10 : -12));
                    double ridge = 42 + i * 10 + (north ? 7 : 0) + 7 * sin(a * .095 + i * 3) +
                                   4 * sin(.24 * a + i) + 1.5 * sin(.67 * a) + .6 * sin(1.3 * a) -
                                   std::min(9., distance * .13);
                    if (b < ridge) {
                        continue;
                    }
                    bool peak = b - ridge < 2 + sin(a * 1.4) + 1.2 * sin(a * .43);
                    int color = north ? (peak ? 0x95b2df : 0x263864) : (peak ? 0xf4b482 : 0x904067);
                    if (i == 1) {
                        color = north ? 0x142d51 : 0x482b57;
                    }
                    if (i == 2) {
                        color = north ? 0x0e222e : 0x211e38;
                    }
                    drawCell(x, y, peak ? pick("/\\AW#") : pick("/\\V:--..x"), color);
                }
            }
        }
    }
    if (!sea) {
        for (int x = 0; x < columns; x += 2 + randomIndex(4)) {
            double edge = abs(x * 2. / columns - 1);
            if (edge > .46) {
                drawPine(x, int(rows * .67),
                         int(rows * (edge - .44) * (.2 + randomIndex(25) * .01)), true);
            }
        }
    }
}

inline void Scene::animateVista(double t) {
    for (auto s : stars) {
        drawCell(s.x, s.y, s.symbol, 0xffedca, .62 + .36 * sin(t + s.x));
    }
    const bool sea = wallpaper == 1, north = wallpaper == 3;
    for (int x = 0; x < columns; x++) {
        double a = (x - columns * .5) * 56.25 / rows;
        if (north) {
            // Animated folds in the curtain, with a sharp green lower edge.
            double low = 29 + 7 * sin(a * .067 + t * .52) + 3 * sin(.16 * a - t * .43) +
                         2 * sin(a * .25 + t * .7);
            double strength = .65 + .24 * sin(a * .44 + t) + .1 * sin(a * 2.4);
            for (int y = 0; y < rows * low / 100; y++) {
                double d = low - y * 100. / rows;
                double light = exp(-d / 14) * strength;
                if (light > .09) {
                    drawCell(x, y,
                             d < 2   ? pick("MW#")
                             : d < 8 ? pick("!|VH")
                                     : pick(":|.'"),
                             d < 6    ? 0x52ffbc
                             : d < 13 ? 0x21cddd
                                      : 0x995aff,
                             light);
                }
            }
        }
        for (int y = int(rows * .67); y < rows; ++y) {
            double depth = y * 100. / rows - 67;
            double ripple =
                sin(a * .32 + t * 1.6 + sin(y * 31.) * 6) + sin(a * .14 - t * 1.1 + y * 5.7);
            double dx = abs(a + (sea ? -38 : 12) + 4 * sin(y * 4 + t));
            bool gold = dx < 14 - depth * .28 + 3 * ripple;
            int color = sea ? 0x2276b4 : north ? 0x22698a : 0x8a4665;
            if (north) {
                color = sin(a * .08 - t * .5 + y * .35) > .3 ? 0x32b69b : 0x5555b3;
            } else if (gold) {
                color = sea ? 0xff6450 : 0xffb34f;
            }
            if (ripple > -.65) {
                drawCell(x, y,
                         ripple > 1    ? '='
                         : ripple > .3 ? '~'
                                       : '-',
                         color, (.65 + .16 * ripple) * (1 - depth * .017));
            }
        }
    }
    if (sea) {
        breakingWave(t);
    } else if (!north) {
        int x = int(columns * .5 + rows * .16 + sin(t * .3) * rows * .08),
            y = int(rows * .76 + sin(t * 2) * .7);
        drawText(x - 4, y, "\\_______/", 0xf4a764);
        for (int i = 1; i <= 6; i++) {
            drawCell(x, y - i, '|', 0xffdca2);
            for (int j = 1; j <= (6 - i) * .75; j++) {
                drawCell(x - j, y - i, '/', 0xffeed3);
            }
        }
    }
}

inline void Scene::breakingWave(double t) {
    // Circular hollow under the crest, merging into a rising wall on the left.
    double cx = -4 + 1.7 * sin(t * .8), cy = 45 + 1.4 * cos(t * .94);
    for (int x = 0; x < columns; x++) {
        double a = (x - columns * .5) * 56.25 / rows - cx;
        for (int y = 0; y < rows; y++) {
            double b = y * 100. / rows - cy;
            double r = hypot(a, b), angle = atan2(b, a);
            double froth =
                sin(11 * angle + t * 2) + sin(21 * angle - t * 2.2) + .7 * sin(a * 2 + t);
            double outer = 32 - .31 * a + froth;
            double inner = 19 + .9 * sin(angle * 5 - t * 2);
            double edge = b + outer;
            edge = b < 0 ? outer - r : outer - abs(a);
            double blend = std::clamp((-a - 22) / 14, 0., 1.);
            edge = edge * (1 - blend) + (b + 29 + (a + 25) * .88 + sin(a * .24 + t) * 2) * blend;
            double tip = 13 - b * .34 + 2 * sin(.73 * a + t);
            if (a > 0 && b < 0 && (b > -8 || a > tip)) {
                continue;
            }
            double hollow = (b < 0 ? r : -a) - inner;
            if (b > 0) {
                hollow += b * b * .036;
            }
            if (b > 15) {
                double wash = b - 23 - 3 * sin(a * .14 + t) - 1.3 * sin(a * .46 - t * 2) - .07 * a;
                double fade = std::clamp((b - 15) / 14, 0., 1.);
                hollow = hollow * (1 - fade) + wash * fade;
                edge = std::max(edge, wash);
                if (b > 28 && sin(a * .22 + t + y * 1.5) < (b - 28) * .065 - 1) {
                    continue;
                }
            }
            double thickness = std::min(edge, hollow);
            if (thickness < 0) {
                continue;
            }
            double stripe = sin(r * .94 + angle * 3 + t * 1.4) + sin(.43 * r + t + angle * 2);
            bool foam = thickness < 2.7 + froth || (a > 7 && b < 0);
            char glyph = foam ? pick("MW@#%*") : stripe > .7 ? pick("W#%/") : pick("/\\|Vx");
            int color = foam           ? 0xf5f4dc
                        : stripe > .8  ? 0x79dce5
                        : stripe > -.4 ? 0x1868b0
                                       : 0x113579;
            drawCell(x, y, glyph, color);
        }
    }
    for (int j = 0; j < 130; j++) {
        double age = fmod(j * .618 + t * .39, 1.);
        double a = cx + 10 + 8 * sin(j * 7.) + age * (11 + 7 * sin(j));
        double b = cy - 24 + 6 * cos(j * 3.) - age * 24 + age * age * 52;
        drawCell(int(columns * .5 + a * rows / 56.25), int(b * rows / 100), j % 4 ? '.' : '*',
                 0xfffbe1, 1 - age * .8);
    }
}
