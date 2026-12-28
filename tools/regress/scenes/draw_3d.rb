# frozen_string_literal: true
#
# FmrbGfx#draw_mesh, #draw_lines3d and FmrbGfx::Camera3D#project
# (doc/line_batch_3d L2, L3, L4): a turning cube, lines cut at the near plane,
# shapes off the screen, a ground grid, and the checks with their messages;
# the fog, the faces turned away and shapes off the view (L4).
# The lines are what the firmware's own calculation sends (the recorder
# builds the boundary's C for the host). The app is written here.

module Draw3dSheet
  module_function

  def define
    Object.const_set(:Draw3dSheetApp, Class.new(FmrbApp) do
      def on_create = clear_user_area
      def on_update = 100
    end)
  end

  def cube
    FmrbGfx::Mesh.new([-20, -20, -20, 20, -20, -20, 20, 20, -20, -20, 20, -20,
                       -20, -20, 20, 20, -20, 20, 20, 20, 20, -20, 20, 20],
                      [0, 1, 1, 2, 2, 3, 3, 0, 4, 5, 5, 6, 6, 7, 7, 4, 0, 4, 1, 5, 2, 6, 3, 7],
                      FmrbGfx::CYAN)
  end

  def camera = FmrbGfx::Camera3D.new(focal: 120, cx: 100, cy: 60, near: 12, far: 1000)

  CUBE_FACES = [[0, 1, 2, 3], [5, 4, 7, 6], [4, 0, 3, 7], [1, 5, 6, 2], [4, 5, 1, 0], [3, 2, 6, 7]].freeze

  def faced_cube(faces = CUBE_FACES)
    FmrbGfx::Mesh.new([-20, -20, -20, 20, -20, -20, 20, 20, -20, -20, 20, -20,
                       -20, -20, 20, 20, -20, 20, 20, 20, 20, -20, 20, 20],
                      [0, 1, 1, 2, 2, 3, 3, 0, 4, 5, 5, 6, 6, 7, 7, 4, 0, 4, 1, 5, 2, 6, 3, 7],
                      FmrbGfx::CYAN, faces: faces)
  end

  def try(s)
    s.mark("drew #{yield}")
  rescue ArgumentError, TypeError => e
    s.mark("#{e.class}: #{e.message}")
  end
end

Regress.app "draw_3d", nil do
  window w: 200, h: 120, name: "Wire"
  klass "Draw3dSheetApp"
  inline { Draw3dSheet.define }

  scene "turning_cube" do |s|
    s.start
    g = s.ivar(:@gfx)
    cube = Draw3dSheet.cube
    cam = Draw3dSheet.camera
    [0, 40, 128, 300].each do |yaw|
      g.clear(0)
      Draw3dSheet.try(s) { g.draw_mesh(cube, cam, 0, 0, 150, yaw: yaw, pitch: yaw / 2, roll: 16) }
      g.present
    end
    # 2x, 1.5x as a Float, a color for this call, the camera turned and moved
    Draw3dSheet.try(s) { g.draw_mesh(cube, cam, -40, 10, 200, scale: 512) }
    Draw3dSheet.try(s) { g.draw_mesh(cube, cam, 40, -10, 200, scale: 1.5, color: FmrbGfx::RED) }
    cam.move_to(30, 20, -50).turn_to(20, -10, 0)
    Draw3dSheet.try(s) { g.draw_mesh(cube, cam, 0, 0, 150, yaw: 64) }
    g.present
  end

  scene "near_and_off" do |s|
    s.start
    g = s.ivar(:@gfx)
    cube = Draw3dSheet.cube
    cam = Draw3dSheet.camera
    # across the near plane: cut where it crosses
    Draw3dSheet.try(s) { g.draw_mesh(cube, cam, 0, 0, 12, yaw: 30) }
    # behind the camera, off to the side, past the far plane: nothing sent
    Draw3dSheet.try(s) { g.draw_mesh(cube, cam, 0, 0, -200) }
    Draw3dSheet.try(s) { g.draw_mesh(cube, cam, 3000, 0, 200) }
    Draw3dSheet.try(s) { g.draw_mesh(cube, cam, 0, 0, 1500) }
    # a color a line
    each = FmrbGfx::Mesh.new([0, 0, 0, 30, 0, 0, 0, 30, 0], [0, 1, 1, 2, 2, 0], [0xE0, 0x1C, 0x03])
    Draw3dSheet.try(s) { g.draw_mesh(each, cam, 0, 0, 100) }
    g.present
  end

  scene "grid" do |s|
    s.start
    g = s.ivar(:@gfx)
    cam = Draw3dSheet.camera
    cam.y = 40
    coords = []
    z = 20
    while z < 1200
      coords.push(-300, 0, z, 300, 0, z)
      z += 60
    end
    x = -300
    while x <= 300
      coords.push(x, 0, 12, x, 0, 1200)
      x += 60
    end
    Draw3dSheet.try(s) { g.draw_lines3d(coords, cam, 0x0C) }
    colors = Array.new(coords.length / 6) { |i| (i * 29) % 256 }
    cam.yaw = 40
    Draw3dSheet.try(s) { g.draw_lines3d(coords, cam, colors) }
    g.present
  end

  scene "fog" do |s|
    s.start
    g = s.ivar(:@gfx)
    cube = Draw3dSheet.cube
    cam = FmrbGfx::Camera3D.new(focal: 120, cx: 100, cy: 60, near: 12, far: 1000,
                                fog_near: 100, fog_far: 600, fog_color: 0x01, fog_steps: 6)
    plain = Draw3dSheet.camera
    s.mark("fog #{[cam.fog_near, cam.fog_far, cam.fog_color, cam.fog_steps].inspect} " \
           "by default #{[plain.fog_near, plain.fog_far, plain.fog_color, plain.fog_steps].inspect}")
    [120, 250, 400, 700].each_with_index do |z, i|
      Draw3dSheet.try(s) { g.draw_mesh(cube, cam, i * 40 - 60, 0, z, yaw: 40, pitch: 20) }
    end
    # a color for the call, fogged too; a grid fading out
    Draw3dSheet.try(s) { g.draw_mesh(cube, cam, 0, 30, 300, yaw: 80, color: FmrbGfx::RED) }
    coords = []
    z = 40
    while z < 900
      coords.push(-200, -40, z, 200, -40, z)
      z += 80
    end
    Draw3dSheet.try(s) { g.draw_lines3d(coords, cam, FmrbGfx::GREEN) }
    cam.fog_far = 0
    Draw3dSheet.try(s) { g.draw_mesh(cube, cam, 0, -30, 400, yaw: 80) }
    g.present
  end

  scene "faces" do |s|
    s.start
    g = s.ivar(:@gfx)
    plain = Draw3dSheet.cube
    faced = Draw3dSheet.faced_cube
    cam = Draw3dSheet.camera
    s.mark("faces #{faced.face_count} #{plain.face_count}")
    [0, 64, 128, 300].each do |yaw|
      Draw3dSheet.try(s) { g.draw_mesh(plain, cam, -40, 0, 200, yaw: yaw, pitch: yaw / 3) }
      Draw3dSheet.try(s) { g.draw_mesh(faced, cam, 40, 0, 200, yaw: yaw, pitch: yaw / 3) }
    end
    # one face only: the other lines are always drawn
    one = Draw3dSheet.faced_cube([[0, 1, 2, 3]])
    Draw3dSheet.try(s) { g.draw_mesh(one, cam, 0, 0, 150, yaw: 512) }
    Draw3dSheet.try(s) { g.draw_mesh(one, cam, 0, 0, 150) }
    # bad faces
    Draw3dSheet.try(s) { Draw3dSheet.faced_cube([[0, 1]]) }
    Draw3dSheet.try(s) { Draw3dSheet.faced_cube([[0, 1, 9]]) }
    Draw3dSheet.try(s) { Draw3dSheet.faced_cube([0, 1, 2]) }
    g.present
  end

  scene "off_view" do |s|
    s.start
    g = s.ivar(:@gfx)
    cube = Draw3dSheet.cube
    cam = Draw3dSheet.camera
    # a row of cubes from far left to far right, some behind, some past the
    # far plane: those off the view return 0, the ones at the edges are cut
    n = []
    x = -600
    while x <= 600
      n << g.draw_mesh(cube, cam, x, 0, 200, yaw: 30)
      x += 100
    end
    n << g.draw_mesh(cube, cam, 0, 0, -100)
    n << g.draw_mesh(cube, cam, 0, 0, 1100)
    n << g.draw_mesh(cube, cam, 0, 400, 200)
    n << g.draw_mesh(cube, cam, 0, -400, 200)
    s.mark("drew #{n.inspect}")
    g.present
  end

  scene "filled" do |s|
    s.start
    g = s.ivar(:@gfx)
    cube = Draw3dSheet.faced_cube
    cam = Draw3dSheet.camera
    # turning, in the default light; the farther one first
    [0, 64, 128, 300].each do |yaw|
      s.mark("depth #{cam.depth(-10, 0, 260)} #{cam.depth(20, 0, 180)}")
      Draw3dSheet.try(s) { g.fill_mesh(cube, cam, -10, 0, 260, yaw: yaw, pitch: yaw / 3) }
      Draw3dSheet.try(s) { g.fill_mesh(cube, cam, 20, 0, 180, yaw: yaw, pitch: yaw / 3, scale: 1.5) }
      g.present
    end
    # lights: from the right, with its dark and steps, and none; the call's color
    Draw3dSheet.try(s) { g.fill_mesh(cube, cam, 0, 0, 150, yaw: 100, pitch: 50, light: [1, 0, 0]) }
    Draw3dSheet.try(s) { g.fill_mesh(cube, cam, 0, 0, 150, yaw: 100, pitch: 50, light: [1, 0, 0, 0, 4]) }
    Draw3dSheet.try(s) { g.fill_mesh(cube, cam, 0, 0, 150, yaw: 100, pitch: 50, light: false) }
    Draw3dSheet.try(s) { g.fill_mesh(cube, cam, 0, 0, 150, yaw: 100, pitch: 50, color: FmrbGfx::RED) }
    # across the near plane, off the area, a color a face, in the fog
    Draw3dSheet.try(s) { g.fill_mesh(cube, cam, 45, -40, 30, yaw: 100) }
    Draw3dSheet.try(s) { g.fill_mesh(cube, cam, 3000, 0, 200) }
    many = FmrbGfx::Mesh.new([-20, -20, 0, 20, -20, 0, 20, 20, 0, -20, 20, 0, 0, 0, 30], [],
                             faces: [[0, 1, 2, 3], [0, 1, 4]], face_colors: [0xE0, 0x1C])
    Draw3dSheet.try(s) { g.fill_mesh(many, cam, 0, 0, 100, pitch: 40, light: false) }
    foggy = FmrbGfx::Camera3D.new(focal: 120, cx: 100, cy: 60, near: 12, fog_near: 100, fog_far: 600, fog_color: 0x92)
    [120, 300, 700].each { |z| Draw3dSheet.try(s) { g.fill_mesh(cube, foggy, 0, 0, z, yaw: 40, pitch: 20) } }
    # what is refused
    Draw3dSheet.try(s) { g.fill_mesh(Draw3dSheet.cube, cam, 0, 0, 100) }
    Draw3dSheet.try(s) { g.fill_mesh(cube, cam, 0, 0, 100, light: [1, 2]) }
    Draw3dSheet.try(s) { FmrbGfx::Mesh.new([0, 0, 0, 1, 0, 0, 0, 1, 0], [], faces: [[0, 1, 2]], face_colors: [1, 2]) }
    g.present
  end

  scene "filled_together" do |s|
    s.start
    g = s.ivar(:@gfx)
    cube = Draw3dSheet.faced_cube
    cam = Draw3dSheet.camera
    # one through the other, turning; the left out numbers
    [0, 64, 300].each do |yaw|
      Draw3dSheet.try(s) { g.fill_meshes([[cube, 0, 0, 200, yaw], [cube, 15, 5, 210, 0, yaw, 0, 1.5, FmrbGfx::RED]], cam) }
      g.present
    end
    Draw3dSheet.try(s) { g.fill_meshes([[cube, 0, 0, 200]], cam, light: false) }
    Draw3dSheet.try(s) { g.fill_meshes([[cube, 0, 0, 200, 100, 50, 0, 256, nil], [cube, 3000, 0, 200]], cam, light: [1, 0, 0, 0, 4]) }
    Draw3dSheet.try(s) { g.fill_meshes([], cam) }
    # what is refused
    Draw3dSheet.try(s) { g.fill_meshes([[cube, 0, 0]], cam) }
    Draw3dSheet.try(s) { g.fill_meshes([[Draw3dSheet.cube, 0, 0, 100]], cam) }
    Draw3dSheet.try(s) { g.fill_meshes([[cam, 0, 0, 100]], cam) }
    g.present
  end

  scene "checks" do |s|
    s.start
    g = s.ivar(:@gfx)
    cam = Draw3dSheet.camera
    s.mark("project #{cam.project(30, 10, 120).inspect} #{cam.project(0, 0, 5).inspect} #{cam.project(0, 0, -50).inspect}")
    s.mark("camera #{[cam.x, cam.y, cam.z, cam.yaw, cam.focal, cam.cx, cam.cy, cam.near, cam.far].inspect}")
    cam.pitch = 10.6
    s.mark("float pitch #{cam.pitch}")
    Draw3dSheet.try(s) { FmrbGfx::Mesh.new([0, 0], [0, 0]).point_count }
    Draw3dSheet.try(s) { FmrbGfx::Mesh.new([0, 0, 0], [0]).point_count }
    Draw3dSheet.try(s) { FmrbGfx::Mesh.new([0, 0, 0, 1, 1, 1], [0, 2]).point_count }
    Draw3dSheet.try(s) { FmrbGfx::Mesh.new([0, 0, 0, 1, 1, 1], [0, 1], [1, 2]).point_count }
    Draw3dSheet.try(s) { FmrbGfx::Mesh.new([0, 0, 0, 1, 1, 1], [0, 1]).line_count }
    Draw3dSheet.try(s) { g.draw_lines3d([0, 0, 1, 1, 1], cam, FmrbGfx::WHITE) }
    Draw3dSheet.try(s) { g.draw_lines3d([0, 0, 50, 1, 1, 50], cam, [1, 2]) }
    max = FmrbGfx.draw_lines_max
    Draw3dSheet.try(s) { g.draw_lines3d([0, 0, 50, 1, 1, 50] * (max + 1), cam, FmrbGfx::WHITE) }
    Draw3dSheet.try(s) { FmrbGfx::Mesh.new([0, 0, 0] * (max + 1), [0, 0]).point_count }
    Draw3dSheet.try(s) { g.draw_mesh(cam, cam, 0, 0, 0) }
  end
end
