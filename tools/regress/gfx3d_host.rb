# frozen_string_literal: true
#
# The firmware's 3D (draw_mesh, draw_lines3d, fill_mesh, Camera3D#project and #depth; doc/line_batch_3d)
# for the draw records: main/app/fmrb_boundary_gfx3d.c and
# components/fmrb_gfx/fmrb_gfx3d.c built into a host library (with
# gfx3d_host.c standing in for draw_lines_raw, fill_triangles_raw and the area) and called with
# Fiddle, so a record holds the 2D lines and triangles the boards would send. Built once
# per source change into the system's temporary directory.
require "fiddle"
require "digest"
require "tmpdir"

module Regress
  module Gfx3dHost
    ROOT = File.expand_path("../..", __dir__)
    SOURCES = [
      File.join(__dir__, "gfx3d_host.c"),
      File.join(ROOT, "main/app/fmrb_boundary_gfx3d.c"),
      File.join(ROOT, "components/fmrb_gfx/fmrb_gfx3d.c"),
      File.join(ROOT, "components/fmrb_gfx/fmrb_gfx3d.h")
    ].freeze
    I32 = Fiddle::TYPE_INT
    PTR = Fiddle::TYPE_VOIDP

    module_function

    def lib
      @lib ||= begin
        key = Digest::SHA256.hexdigest(SOURCES.map { |f| File.read(f) }.join)[0, 16]
        so = File.join(Dir.tmpdir, "fmrb_gfx3d_host_#{key}.so")
        unless File.exist?(so)
          tmp = "#{so}.#{Process.pid}"
          ok = system("gcc", "-std=gnu11", "-O1", "-shared", "-fPIC",
                      "-I#{File.join(__dir__, '../../test/gfx3d/stub')}",
                      "-I#{File.join(ROOT, 'components/fmrb_gfx')}",
                      "-I#{File.join(ROOT, 'components/fmrb_common/include')}",
                      "-o", tmp, *SOURCES.grep(/\.c\z/))
          raise "gfx3d_host: build failed" unless ok
          File.rename(tmp, so)
        end
        Fiddle.dlopen(so)
      end
    end

    def fn(name, args, ret)
      @fns ||= {}
      @fns[name] ||= Fiddle::Function.new(lib[name], args, ret)
    end

    # Runs a raw function after setting the area and the limit; the lines
    # it sent as [[x0, y0, x1, y1, color], ...] (triangles: numbers 6, of
    # x2, y2 too) and its result.
    def run(w, h, max, numbers = 4)
      fn("g3d_host_set", [I32, I32, I32], Fiddle::TYPE_VOID).call(w, h, max)
      r = yield
      n = fn("g3d_host_kept", [], I32).call
      xy = fn("g3d_host_xy", [I32], I32)
      col = fn("g3d_host_color", [I32], I32)
      [Array.new(n) { |i| [*Array.new(numbers) { |j| xy.call(numbers * i + j) }, col.call(i)] }, r]
    end

    def draw_mesh(w, h, max, cam, points, edges, colors, cull, pose)
      f = fn("fmrb_bnd_gfx_draw_mesh_raw", [I32] + [PTR, I32] * 6, I32)
      run(w, h, max) do
        f.call(0, cam, cam.bytesize, points, points.bytesize, edges, edges.bytesize,
               colors, colors.bytesize, cull, cull.bytesize, pose, pose.bytesize)
      end
    end

    def fill_mesh(w, h, max, cam, points, faces, colors, cull, pose, light)
      f = fn("fmrb_bnd_gfx_fill_mesh_raw", [I32] + [PTR, I32] * 7, I32)
      run(w, h, max, 6) do
        f.call(0, cam, cam.bytesize, points, points.bytesize, faces, faces.bytesize,
               colors, colors.bytesize, cull, cull.bytesize, pose, pose.bytesize, light, light.bytesize)
      end
    end

    # shapes: [pose, points, faces, colors, cull, face count] each.
    def fill_shapes(w, h, max, cam, shapes, light)
      heads = shapes.map { |s| s[0] + s[1, 4].map(&:bytesize).pack("l<4") }.join
      data = shapes.flat_map { |s| s[1, 4].map(&:b) }.join
      f = fn("g3d_host_fill_shapes", [PTR, I32, PTR, PTR, I32, PTR, I32, I32], I32)
      run(w, h, max, 6) do
        f.call(cam, cam.bytesize, heads, data, shapes.length, light, light.bytesize, shapes.sum { |s| s[5] })
      end
    end

    def depth(cam, x, y, z) = fn("fmrb_g3d_depth", [PTR, I32, I32, I32], I32).call(cam, x, y, z)

    # A shape's cull data (fmrb_g3d_cull_build): faces is the packed form
    # (each face its count, then its point numbers, all uint16).
    def cull(points, edges, faces)
      nf = 0
      at = 0
      while at < faces.bytesize
        at += 2 + 2 * faces.byteslice(at, 2).unpack1("S<")
        nf += 1
      end
      size = fn("fmrb_g3d_cull_size", [I32, I32], I32).call(nf, edges.bytesize / 4)
      out = "\0" * size
      f = fn("fmrb_g3d_cull_build", [PTR, I32, PTR, I32, PTR, I32, PTR, I32], I32)
      r = f.call(points, points.bytesize / 12, edges, edges.bytesize / 4, faces, faces.bytesize, out, size)
      raise "gfx3d_host: cull data not made" unless r == size
      out
    end

    def draw_lines3d(w, h, max, cam, coords, colors)
      f = fn("fmrb_bnd_gfx_draw_lines3d_raw", [I32] + [PTR, I32] * 3, I32)
      run(w, h, max) { f.call(0, cam, cam.bytesize, coords, coords.bytesize, colors, colors.bytesize) }
    end

    def project(cam, x, y, z)
      f = fn("fmrb_bnd_gfx_project3d_raw", [PTR, I32, I32, I32, I32, PTR, I32], I32)
      out = "\0" * 8
      r = f.call(cam, cam.bytesize, x, y, z, out, 8)
      r == 8 ? out.unpack("l<2") : nil
    end
  end
end
