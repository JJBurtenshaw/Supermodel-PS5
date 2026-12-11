# Supermodel PS5: the Vulkan port

Merged into `main`: this is the PS5 build (see the top-level `README.md`). The OpenGL builds are kept for reference.

Vulkan on the PS5 is RADV, Mihawk-99's port of Mesa's AMD driver, linked into
the title and presenting through `VK_KHR_display`. The toolchain is a
StubStation-PS5 checkout's (see the top of `build-vk.sh`), and the screen
follows StubStation's findings on 60/120 Hz and VRR
(`Src/OSD/PS5/Vulkan/VkPresenter.*`).

    ps5/vulkan/build-vk.sh ~/StubStation-PS5 0.2.0-vk1

## Stages

1. **Bring-up test** (`VkBringUp.cpp`, this build): RADV starts, the display
   modes are listed, a pacing pattern is drawn at 57.52 Hz (Model 3 and 2),
   60 Hz (System 32) or the screen's own rate. Two packages: `PPSA99031`
   (StubStation's VRR attribute3, 0x80040) and `PPSA99032` (the OpenGL
   build's, 0x40040). Log: `/data/supermodel/Log/vulkan-bringup.txt`.
2. Model 2 and System 32, whose pictures are drawn by the CPU, through the
   same presenter.
3. Model 3: a Vulkan renderer after Igloo-Garage's Model-3-Vulkan (its
   attribution headers kept).
4. Model 1 and the menu.
