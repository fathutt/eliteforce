#!/usr/bin/env python3
"""CIN-01: Extract original EF1 Bink audio stems (.ogg) and generate all 21
real-time 3D Vulkan engine space cutscene scripts (cinematics/*.dfscript)."""

import concurrent.futures
import glob
import os
import subprocess
import sys
import tempfile
import zipfile

RETAIL_DIR = "/mnt/f/eliteforce/retail/ef1/BaseEF"
OUT_DATA = "/home/ivan/eliteforce/data/ef1"

# Each entry defines the tailored 3D space staging matching the original EF1 Bink cutscene.
SCENES = {
    "eflogo": {
        "title": "STAR TREK: VOYAGER - ELITE FORCE",
        "skydome": "model/sky/neb1-stardome.dfo",
        "cam": [
            (0.0, (-340, -180, 90), (0, 0, 0), 58),
            (0.5, (-140, -210, 50), (20, 0, 0), 50),
            (1.0, (240, -160, 70), (0, 0, 0), 54),
        ],
        "actors": [
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-180, 20, -10), (140, -10, 15), (0, 8, -4), (-3, 18, 5), 140, 0),
        ],
        "lights": [(0.0, 1.0, (320, -220, 260), (320, -220, 260), (1.0, 0.94, 0.85), 1600, 0.0)],
        "beams": [],
    },
    "intro": {
        "title": "THE FORGE AMBUSH",
        "skydome": "model/sky/sky_brecha-rift.dfo",
        "cam": [
            (0.0, (-360, -190, 85), (0, 0, 0), 60),
            (0.35, (-160, -140, 45), (30, 10, 0), 52),
            (0.7, (140, -220, 100), (40, 40, -10), 56),
            (1.0, (280, -140, 60), (80, 30, 0), 50),
        ],
        "actors": [
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-210, 0, 0), (80, 25, -10), (0, 6, 0), (4, 16, -8), 135, 0),
            ("model/vehicle/drull-capital-ship.dfo", 0.25, 1.0, (260, 180, 60), (170, 90, 20), (0, 210, 4), (0, 225, -4), 190, 0),
            ("model/sky/m4-station-main.dfo", 0.55, 1.0, (420, 240, -40), (340, 180, -30), (0, 45, 0), (0, 65, 0), 260, 4),
            ("model/vehicle/dallas-dmg1.dfo", 0.6, 1.0, (-90, 240, -70), (-70, 210, -60), (12, 110, 18), (15, 125, 22), 110, 2),
        ],
        "lights": [
            (0.0, 1.0, (300, -260, 240), (260, -180, 220), (0.85, 0.92, 1.0), 1600, 0.0),
            (0.35, 0.75, (140, 80, 20), (60, 20, 0), (0.2, 0.95, 1.0), 1400, 3.0),
        ],
        "beams": [
            (0.38, 0.68, (180, 100, 25), (10, 15, -5), (0.2, 0.92, 1.0), 8.0),
        ],
    },
    "st_01": {
        "title": "USS VOYAGER ON PATROL",
        "skydome": "model/sky/neb1-stardome.dfo",
        "cam": [
            (0.0, (-240, -130, 50), (0, 0, 0), 56),
            (1.0, (140, -140, 40), (20, 0, 0), 50),
        ],
        "actors": [
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-90, 0, 0), (90, 10, 5), (0, 5, -2), (0, 12, 2), 130, 0),
        ],
        "lights": [(0.0, 1.0, (260, -200, 220), (260, -200, 220), (1.0, 0.95, 0.88), 1500, 0.0)],
        "beams": [],
    },
    "st_02": {
        "title": "DAMPENING FIELD AMBUSH",
        "skydome": "model/sky/sky_brecha-rift.dfo",
        "cam": [
            (0.0, (-260, -160, 70), (0, 0, 0), 58),
            (0.5, (-80, -180, 40), (40, 20, 0), 52),
            (1.0, (180, -150, 80), (30, 30, 0), 56),
        ],
        "actors": [
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-120, -10, 0), (20, 15, -15), (0, 10, 0), (8, 28, -14), 130, 0),
            ("model/vehicle/drull-capital-ship.dfo", 0.15, 1.0, (240, 140, 50), (140, 90, 20), (0, 210, 0), (0, 225, 6), 175, 0),
        ],
        "lights": [
            (0.0, 1.0, (280, -220, 220), (280, -220, 220), (0.85, 0.9, 1.0), 1400, 0.0),
            (0.25, 0.9, (120, 75, 15), (20, 15, -15), (0.15, 0.95, 1.0), 1500, 4.0),
        ],
        "beams": [
            (0.25, 0.85, (145, 92, 20), (0, 10, -10), (0.18, 0.95, 1.0), 9.0),
        ],
    },
    "st_04": {
        "title": "THE SHIP GRAVEYARD",
        "skydome": "model/sky/sky_brecha-rift.dfo",
        "cam": [
            (0.0, (-380, -240, 110), (20, 40, 0), 58),
            (0.5, (-80, -270, 75), (40, 50, 0), 54),
            (1.0, (240, -220, 95), (20, 30, -10), 56),
        ],
        "actors": [
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-150, -70, -10), (40, -40, 0), (0, 14, 0), (0, 20, 2), 105, 0),
            ("model/vehicle/dallas-dmg1.dfo", 0.0, 1.0, (170, 120, 45), (165, 115, 40), (14, 140, -22), (18, 150, -18), 105, 2),
            ("model/vehicle/rom_warbird.dfo", 0.0, 1.0, (-220, 200, -55), (-210, 195, -50), (-10, 50, 18), (-8, 58, 22), 115, 1),
            ("model/vehicle/borg-sphere.dfo", 0.0, 1.0, (320, 320, -60), (310, 310, -55), (0, 0, 0), (0, 35, 0), 140, 3),
        ],
        "lights": [(0.0, 1.0, (240, -240, 260), (240, -240, 260), (0.85, 0.92, 1.0), 1600, 0.0)],
        "beams": [],
    },
    "st_05": {
        "title": "APPROACHING THE STASIS VESSEL",
        "skydome": "model/sky/neb1-stardome.dfo",
        "cam": [
            (0.0, (-220, -140, 50), (30, 20, 0), 56),
            (1.0, (40, -150, 35), (80, 40, 0), 50),
        ],
        "actors": [
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-130, -20, 0), (-40, 0, 0), (0, 15, 0), (0, 18, 0), 110, 0),
            ("model/vehicle/drull-capital-ship.dfo", 0.0, 1.0, (170, 90, 10), (150, 80, 10), (0, 200, 8), (0, 208, 5), 165, 0),
        ],
        "lights": [(0.0, 1.0, (240, -180, 220), (240, -180, 220), (0.75, 0.95, 1.0), 1500, 0.0)],
        "beams": [],
    },
    "st_06": {
        "title": "ETHERIAN STASIS VESSEL",
        "skydome": "model/sky/neb1-stardome.dfo",
        "cam": [
            (0.0, (-180, -150, 45), (40, 20, 0), 54),
            (1.0, (-20, -120, 25), (60, 30, 0), 46),
        ],
        "actors": [
            ("model/vehicle/drull-capital-ship.dfo", 0.0, 1.0, (70, 35, 0), (60, 30, 0), (4, 195, 6), (6, 210, 4), 175, 0),
            ("model/vehicle/e-shuttle-ext.dfo", 0.0, 1.0, (-120, -40, -10), (-15, 5, 0), (0, 20, 0), (0, 25, -4), 32, 0),
        ],
        "lights": [(0.0, 1.0, (200, -160, 180), (200, -160, 180), (0.6, 0.95, 1.0), 1500, 0.0)],
        "beams": [],
    },
    "st_07": {
        "title": "VOYAGER HOLDING POSITION",
        "skydome": "model/sky/neb1-stardome.dfo",
        "cam": [
            (0.0, (-210, -130, 40), (0, 0, 0), 54),
            (1.0, (-120, -150, 55), (10, 0, 0), 50),
        ],
        "actors": [
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-20, 0, 0), (20, 5, 0), (0, 12, 0), (0, 18, 2), 130, 0),
        ],
        "lights": [(0.0, 1.0, (240, -180, 220), (240, -180, 220), (0.95, 0.95, 1.0), 1500, 0.0)],
        "beams": [],
    },
    "st_08": {
        "title": "COURSE FOR THE SCAVENGER SHIP",
        "skydome": "model/sky/sky_brecha-rift.dfo",
        "cam": [
            (0.0, (-240, -140, 60), (0, 0, 0), 56),
            (1.0, (80, -160, 45), (50, 20, 0), 52),
        ],
        "actors": [
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-120, 0, 0), (20, 15, 5), (0, 12, 0), (0, 22, -4), 125, 0),
            ("model/sky/m4-station-main.dfo", 0.0, 1.0, (260, 150, 20), (230, 130, 15), (5, 40, 0), (5, 52, 0), 195, 2),
        ],
        "lights": [(0.0, 1.0, (260, -200, 220), (260, -200, 220), (1.0, 0.88, 0.72), 1500, 0.0)],
        "beams": [],
    },
    "st_09": {
        "title": "SHUTTLE APPROACH TO SCAVENGER HULK",
        "skydome": "model/sky/sky_brecha-rift.dfo",
        "cam": [
            (0.0, (-200, -150, 50), (40, 20, 0), 56),
            (0.5, (-60, -140, 35), (80, 40, 0), 50),
            (1.0, (80, -120, 25), (120, 60, 0), 48),
        ],
        "actors": [
            ("model/vehicle/e-shuttle-ext.dfo", 0.0, 1.0, (-140, -40, -10), (70, 30, 5), (0, 22, 0), (0, 18, -5), 34, 0),
            ("model/sky/m4-station-main.dfo", 0.0, 1.0, (190, 95, 0), (185, 90, 0), (0, 30, 8), (0, 42, 8), 210, 2),
            ("model/vehicle/dallas-dmg1.dfo", 0.0, 1.0, (-40, 160, -45), (-35, 155, -45), (18, 95, 12), (20, 102, 14), 95, 0),
        ],
        "lights": [(0.0, 1.0, (220, -180, 200), (220, -180, 200), (1.0, 0.85, 0.65), 1500, 0.0)],
        "beams": [],
    },
    "st_10": {
        "title": "BORG SIGNATURE DETECTED",
        "skydome": "model/sky/neb1-stardome.dfo",
        "cam": [
            (0.0, (-230, -130, 50), (0, 0, 0), 56),
            (1.0, (-90, -160, 60), (40, 20, 0), 50),
        ],
        "actors": [
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-90, 0, 0), (-20, 10, 0), (0, 14, 0), (0, 22, -3), 120, 0),
            ("model/vehicle/borg-sphere.dfo", 0.0, 1.0, (210, 120, 20), (190, 110, 15), (0, 0, 0), (0, 25, 0), 155, 3),
        ],
        "lights": [(0.0, 1.0, (200, 100, 140), (180, 90, 120), (0.35, 1.0, 0.45), 1500, 1.5)],
        "beams": [],
    },
    "st_11": {
        "title": "THE BORG COLLECTIVE",
        "skydome": "model/sky/neb1-stardome.dfo",
        "cam": [
            (0.0, (-340, -230, 75), (40, 20, 0), 56),
            (1.0, (-140, -200, 45), (70, 35, 0), 50),
        ],
        "actors": [
            ("model/vehicle/borg-sphere.dfo", 0.0, 1.0, (140, 80, 0), (130, 75, 0), (0, 0, 0), (0, 30, 0), 150, 4),
            ("model/vehicle/e-shuttle-ext.dfo", 0.0, 1.0, (-180, -70, -15), (-50, -20, 0), (0, 24, 0), (0, 26, -4), 34, 0),
        ],
        "lights": [(0.0, 1.0, (120, -120, 180), (100, -100, 160), (0.3, 1.0, 0.4), 1600, 2.0)],
        "beams": [(0.2, 0.95, (60, 40, 0), (-70, -25, -4), (0.2, 1.0, 0.35), 5.0)],
    },
    "st_12": {
        "title": "ESCAPE FROM THE BORG",
        "skydome": "model/sky/neb1-stardome.dfo",
        "cam": [
            (0.0, (-180, -160, 45), (0, 0, 0), 56),
            (1.0, (140, -160, 55), (-40, 0, 0), 52),
        ],
        "actors": [
            ("model/vehicle/borg-sphere.dfo", 0.0, 1.0, (140, 90, 10), (150, 100, 10), (0, 10, 0), (0, 35, 0), 170, 4),
            ("model/vehicle/e-shuttle-ext.dfo", 0.0, 1.0, (50, 40, 0), (-130, -30, 10), (0, 205, 0), (0, 195, 8), 32, 0),
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-210, -40, 15), (-170, -25, 10), (0, 15, 0), (0, 20, 0), 125, 0),
        ],
        "lights": [(0.0, 1.0, (150, 80, 120), (150, 80, 120), (0.35, 1.0, 0.45), 1500, 2.0)],
        "beams": [(0.1, 0.5, (110, 70, 5), (-20, 10, 5), (0.25, 1.0, 0.35), 6.0)],
    },
    "st_13": {
        "title": "RED ALERT - SPECIES 8472",
        "skydome": "model/sky/sky_brecha-rift.dfo",
        "cam": [
            (0.0, (-220, -140, 55), (0, 0, 0), 56),
            (1.0, (-100, -160, 35), (15, 0, 0), 50),
        ],
        "actors": [
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-40, 0, 0), (30, 10, -5), (0, 12, 0), (-2, 20, -6), 135, 0),
        ],
        "lights": [(0.0, 1.0, (220, -180, 200), (220, -180, 200), (1.0, 0.45, 0.3), 1600, 3.0)],
        "beams": [],
    },
    "st_14": {
        "title": "THE TERRAN DREADNOUGHT",
        "skydome": "model/sky/sky_brecha-rift.dfo",
        "cam": [
            (0.0, (-280, -160, 75), (0, 0, 0), 58),
            (0.5, (-60, -190, 50), (45, 25, 0), 52),
            (1.0, (160, -150, 60), (60, 30, 0), 50),
        ],
        "actors": [
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-160, -25, 0), (-40, -5, 0), (0, 12, 0), (0, 18, 0), 115, 0),
            ("model/vehicle/galaxy.dfo", 0.0, 1.0, (170, 95, 15), (140, 80, 10), (0, 205, 6), (0, 212, 4), 190, 0),
        ],
        "lights": [(0.0, 1.0, (260, -220, 240), (260, -220, 240), (1.0, 0.85, 0.72), 1600, 0.0)],
        "beams": [],
    },
    "st_15": {
        "title": "BOARDING THE DREADNOUGHT",
        "skydome": "model/sky/sky_brecha-rift.dfo",
        "cam": [
            (0.0, (-190, -140, 45), (40, 20, 0), 54),
            (1.0, (30, -130, 30), (80, 40, 0), 48),
        ],
        "actors": [
            ("model/vehicle/galaxy.dfo", 0.0, 1.0, (110, 55, 0), (105, 50, 0), (0, 200, 4), (0, 208, 2), 195, 0),
            ("model/vehicle/e-shuttle-ext.dfo", 0.0, 1.0, (-120, -30, -10), (35, 20, 0), (0, 20, 0), (0, 18, -3), 32, 0),
        ],
        "lights": [(0.0, 1.0, (240, -180, 220), (240, -180, 220), (1.0, 0.9, 0.8), 1500, 0.0)],
        "beams": [],
    },
    "st_16a": {
        "title": "DREADNOUGHT BREAKAWAY",
        "skydome": "model/sky/sky_brecha-rift.dfo",
        "cam": [
            (0.0, (-280, -170, 75), (20, 10, 0), 58),
            (0.5, (20, -200, 55), (0, 0, 0), 52),
            (1.0, (240, -150, 70), (-40, 10, 0), 56),
        ],
        "actors": [
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-110, -20, 0), (130, 30, 15), (0, 15, 0), (-4, 24, -8), 130, 0),
            ("model/vehicle/galaxy.dfo", 0.0, 1.0, (150, 120, -10), (170, 140, -20), (8, 210, 14), (16, 228, 22), 185, 1),
        ],
        "lights": [
            (0.0, 1.0, (260, -220, 240), (260, -220, 240), (0.95, 0.88, 0.8), 1500, 0.0),
            (0.4, 0.8, (155, 125, -10), (165, 135, -15), (1.0, 0.55, 0.2), 1800, 5.0),
        ],
        "beams": [(0.2, 0.55, (-10, 5, 5), (145, 115, -10), (1.0, 0.65, 0.2), 6.0)],
    },
    "st_1718": {
        "title": "ASSAULT ON THE FORGE",
        "skydome": "model/sky/sky_brecha-rift.dfo",
        "cam": [
            (0.0, (-340, -200, 95), (40, 20, 0), 60),
            (0.5, (-80, -210, 60), (90, 45, 0), 54),
            (1.0, (170, -170, 75), (120, 60, 0), 50),
        ],
        "actors": [
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-200, -40, 0), (-20, 10, 10), (0, 16, 0), (0, 20, -5), 120, 0),
            ("model/vehicle/e-shuttle-ext.dfo", 0.2, 1.0, (-130, -20, -10), (95, 45, 5), (0, 22, 0), (0, 18, -4), 30, 0),
            ("model/sky/k7starbase.dfo", 0.0, 1.0, (230, 120, 0), (220, 115, 0), (0, 15, 0), (0, 45, 0), 250, 3),
            ("model/sky/m4-station-main.dfo", 0.0, 1.0, (230, 120, -50), (220, 115, -50), (0, 60, 0), (0, 80, 0), 190, 2),
        ],
        "lights": [
            (0.0, 1.0, (260, -220, 260), (260, -220, 260), (1.0, 0.78, 0.6), 1600, 0.0),
            (0.3, 1.0, (220, 115, 0), (220, 115, 0), (0.3, 0.85, 1.0), 1700, 2.5),
        ],
        "beams": [(0.35, 0.75, (-70, -5, 5), (200, 105, 0), (1.0, 0.6, 0.2), 7.0)],
    },
    "st_19": {
        "title": "DESTRUCTION OF THE FORGE CORE",
        "skydome": "model/sky/sky_brecha-rift.dfo",
        "cam": [
            (0.0, (-250, -160, 65), (60, 30, 0), 58),
            (0.5, (-120, -180, 50), (70, 35, 0), 54),
            (1.0, (120, -190, 80), (60, 30, 0), 62),
        ],
        "actors": [
            ("model/sky/k7starbase.dfo", 0.0, 0.85, (80, 40, 0), (80, 40, 0), (0, 0, 0), (8, 30, 10), 230, 5),
            ("model/vehicle/borg-sphere-explode.dfo", 0.35, 1.0, (80, 40, 0), (80, 40, 0), (0, 0, 0), (20, 90, 15), 260, 18),
        ],
        "lights": [
            (0.0, 1.0, (80, 40, 60), (80, 40, 60), (1.0, 0.6, 0.25), 2200, 6.0),
            (0.4, 1.0, (80, 40, 0), (80, 40, 0), (1.0, 0.9, 0.7), 3000, 8.0),
        ],
        "beams": [
            (0.1, 0.5, (80, 40, -120), (80, 40, 160), (0.3, 0.95, 1.0), 12.0),
        ],
    },
    "st_20": {
        "title": "EVACUATION FROM THE FORGE",
        "skydome": "model/sky/sky_brecha-rift.dfo",
        "cam": [
            (0.0, (-280, -180, 75), (20, 10, 0), 58),
            (0.5, (-60, -200, 60), (-10, 0, 0), 54),
            (1.0, (180, -160, 65), (-80, -20, 0), 52),
        ],
        "actors": [
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-90, -20, 0), (-220, -60, 25), (0, 195, 0), (-6, 205, 10), 130, 0),
            ("model/vehicle/borg-sphere-explode.dfo", 0.0, 1.0, (150, 90, 0), (170, 100, 0), (0, 0, 0), (25, 120, 20), 270, 14),
        ],
        "lights": [
            (0.0, 1.0, (150, 90, 40), (160, 95, 40), (1.0, 0.65, 0.25), 2600, 5.0),
            (0.0, 1.0, (-200, -140, 180), (-200, -140, 180), (0.85, 0.92, 1.0), 1200, 0.0),
        ],
        "beams": [],
    },
    "st_21": {
        "title": "VOYAGER WARPS HOMEWARD",
        "skydome": "model/sky/neb1-stardome.dfo",
        "cam": [
            (0.0, (-260, -140, 55), (0, 0, 0), 56),
            (0.65, (-120, -150, 40), (40, 0, 0), 52),
            (1.0, (-60, -150, 35), (240, 0, 0), 46),
        ],
        "actors": [
            ("model/vehicle/voyager.dfo", 0.0, 1.0, (-120, 0, 0), (460, 0, 10), (0, 0, 0), (0, 0, 0), 135, 0),
        ],
        "lights": [
            (0.0, 1.0, (240, -200, 220), (240, -200, 220), (1.0, 0.96, 0.9), 1500, 0.0),
            (0.65, 1.0, (180, 0, 5), (460, 0, 10), (0.4, 0.85, 1.0), 2200, 4.0),
        ],
        "beams": [
            (0.72, 0.98, (120, 0, 5), (520, 0, 10), (0.45, 0.88, 1.0), 10.0),
        ],
    },
}


def extract_audio_and_duration(item):
    stem, (pk3, member) = item
    audio_dir = os.path.join(OUT_DATA, "sound", "cinematics")
    os.makedirs(audio_dir, exist_ok=True)
    ogg_path = os.path.join(audio_dir, stem + ".ogg")

    with tempfile.NamedTemporaryFile(suffix=".bik", delete=False) as tmp:
        tmp_path = tmp.name
        with zipfile.ZipFile(pk3) as z:
            tmp.write(z.read(member))
    try:
        pr = subprocess.run(
            ["ffprobe", "-v", "error", "-show_entries", "format=duration",
             "-of", "default=noprint_wrappers=1:nokey=1", tmp_path],
            capture_output=True, text=True, check=True,
        )
        dur_ms = max(2000, int(round(float(pr.stdout.strip()) * 1000.0)))
        if not (os.path.exists(ogg_path) and os.path.getsize(ogg_path) > 1000):
            subprocess.run(
                ["ffmpeg", "-y", "-v", "error", "-i", tmp_path,
                 "-vn", "-c:a", "libvorbis", "-q:a", "6", ogg_path],
                capture_output=True, text=True, check=True,
            )
        return stem, dur_ms
    finally:
        if os.path.exists(tmp_path):
            os.unlink(tmp_path)


def emit_dfscript(stem, dur_ms, spec):
    lines = [
        "@version 1",
        "@kind data",
        "",
        f"# CIN-01 real-time 3D engine cutscene replacing EF1 {stem}.bik",
        "cinematic {",
        f"\tid: {stem}",
        f"\ttitle: \"{spec['title']}\"",
        f"\tduration_ms: {dur_ms}",
        f"\taudio: sound/cinematics/{stem}.ogg",
        f"\tskydome: {spec['skydome']}",
        "\tsky_radius: 1400",
    ]
    for idx, (frac, pos, look, fov) in enumerate(spec["cam"]):
        t = int(round(frac * dur_ms))
        lines += [
            f"\tcamera_key_{idx} {{",
            f"\t\tat_ms: {t}",
            f"\t\tpos: ({pos[0]}, {pos[1]}, {pos[2]})",
            f"\t\tlook_at: ({look[0]}, {look[1]}, {look[2]})",
            f"\t\tfov: {fov}",
            "\t}",
        ]
    for idx, (model, f0, f1, p0, p1, a0, a1, rad, spin) in enumerate(spec["actors"]):
        lines += [
            f"\tactor_{idx} {{",
            f"\t\tmodel: {model}",
            f"\t\tstart_ms: {int(round(f0 * dur_ms))}",
            f"\t\tend_ms: {int(round(f1 * dur_ms))}",
            f"\t\tpos0: ({p0[0]}, {p0[1]}, {p0[2]})",
            f"\t\tpos1: ({p1[0]}, {p1[1]}, {p1[2]})",
            f"\t\tangles0: ({a0[0]}, {a0[1]}, {a0[2]})",
            f"\t\tangles1: ({a1[0]}, {a1[1]}, {a1[2]})",
            f"\t\ttarget_radius: {rad}",
            f"\t\tspin_yaw: {spin}",
            "\t}",
        ]
    for idx, (f0, f1, p0, p1, col, inten, pulse) in enumerate(spec["lights"]):
        lines += [
            f"\tlight_{idx} {{",
            f"\t\tstart_ms: {int(round(f0 * dur_ms))}",
            f"\t\tend_ms: {int(round(f1 * dur_ms))}",
            f"\t\tpos0: ({p0[0]}, {p0[1]}, {p0[2]})",
            f"\t\tpos1: ({p1[0]}, {p1[1]}, {p1[2]})",
            f"\t\tcolor: ({col[0]}, {col[1]}, {col[2]})",
            f"\t\tintensity: {inten}",
            f"\t\tpulse_hz: {pulse}",
            "\t}",
        ]
    for idx, (f0, f1, p0, p1, col, rad) in enumerate(spec["beams"]):
        lines += [
            f"\tbeam_{idx} {{",
            f"\t\tstart_ms: {int(round(f0 * dur_ms))}",
            f"\t\tend_ms: {int(round(f1 * dur_ms))}",
            f"\t\tfrom: ({p0[0]}, {p0[1]}, {p0[2]})",
            f"\t\tto: ({p1[0]}, {p1[1]}, {p1[2]})",
            f"\t\tcolor: ({col[0]}, {col[1]}, {col[2]})",
            f"\t\tradius: {rad}",
            "\t}",
        ]
    lines.append("}")
    return "\n".join(lines) + "\n"


def main():
    entries = {}
    for p in sorted(glob.glob(os.path.join(RETAIL_DIR, "*.pk3"))):
        with zipfile.ZipFile(p) as z:
            for n in z.namelist():
                ln = n.lower()
                if ln.endswith(".bik") and not ln.endswith("_lo.bik"):
                    stem = os.path.splitext(os.path.basename(ln))[0]
                    entries[stem] = (p, n)

    cin_dir = os.path.join(OUT_DATA, "cinematics")
    os.makedirs(cin_dir, exist_ok=True)

    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as ex:
        results = list(ex.map(extract_audio_and_duration, sorted(entries.items())))

    generated = 0
    for stem, dur_ms in results:
        spec = SCENES.get(stem, SCENES["st_01"])
        out_path = os.path.join(cin_dir, stem + ".dfscript")
        with open(out_path, "w", encoding="ascii") as f:
            f.write(emit_dfscript(stem, dur_ms, spec))
        generated += 1

    print(f"CIN-01 generated {generated}/{len(entries)} real-time 3D space cutscenes + .ogg audio stems")
    return 0


if __name__ == "__main__":
    sys.exit(main())
