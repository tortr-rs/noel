-- SPDX-License-Identifier: GPL-3.0-or-later
-- Copyright (c) 2026 The Chamesle Project
-- Chamesle's C, and no brand above the menu: its title says it
return {
	brand = {
		ascii = { image = { "" } },
	},
	logo = {
		ascii = {
			image = {
				"\027[31m       ______________",
				"\027[31m     /\027[32m  ____________\027[31m  \\",
				"\027[31m   /\027[32m  /\027[34m  __________\027[32m  \\\027[31m  \\",
				"\027[31m  /\027[32m  /\027[34m  /  ______  \\\027[32m  \\\027[31m  \\",
				"\027[31m |\027[32m  |\027[34m  |  /      \\  |\027[32m  |\027[31m  |",
				"\027[31m |\027[32m  |\027[34m  | |        | |\027[32m  |\027[31m  |",
				"\027[31m |\027[32m  |\027[34m  | |        | |\027[32m  |\027[31m  |",
				"\027[31m |\027[32m  |\027[34m  | |        | |\027[32m  |\027[31m  |",
				"\027[31m |\027[32m  |\027[34m  | |        | |\027[32m  |\027[31m  |",
				"\027[31m |__\027[32m|__\027[34m|_|        |_|\027[32m__|\027[31m__|\027[m",
			},
			requires_color = true,
			shift = {x = 2, y = 3},
		},
		fb = {
			image = "/boot/images/chamesle.png",
			width = 22,
			shift = {x = 3, y = 1},
		},
	}
}
