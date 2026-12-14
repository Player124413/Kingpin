# Copyright (C) 2026 The Community Kingpin contributors
#
# This program is free software; you can redistribute it and/or
# modify it under the terms of the GNU General Public License
# as published by the Free Software Foundation; either version 2
# of the License, or (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
#
# See the GNU General Public License for more details.

from gen.scene import Scene
from scenes.common import scene


@scene(("drop", "Corrupt tga file"))
def damaged_tga_short(s: Scene) -> None:
    """a TGA picture that ends before its pixels: the renderer drops"""
    s.begin("gen_rooms")
    s.drop('RegisterPic "/textures/gen/damaged.tga"', "Corrupt tga file")
    s.frame(None, twod=["DrawFill 0 0 640 480 4"])
