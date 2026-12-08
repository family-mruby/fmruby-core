# BMI270 six-axis IMU driver (pure Ruby, uses the I2C gem).
# Used on M5Stack Tab5 (Modern), where the part shares the internal I2C bus
# with the touch controller, the IO expanders, the codec and the RTC, and on
# the M5StickS3 (system I2C, with the power controller and the codec). On
# both the bus is serialized by the display driver, so ordinary I2C calls
# from an app are safe there.
#
# The sensor answers on the bus straight after reset but produces no
# measurement until an 8192-byte configuration image is written into its
# internal memory. The image is a file in the filesystem rather than a Ruby
# literal, so it stays out of the firmware and can be streamed in chunks:
#
#   i2c = I2C.new(unit: :ESP32_I2C1, sda_pin: ..., scl_pin: ...)
#   imu = BMI270.new(i2c)
#   imu.init
#   a = imu.read_accel   # {x:, y:, z:} in g

class BMI270
  CHIP_ID       = 0x24
  DEFAULT_ADDRS = [0x68, 0x69]
  CONFIG_PATH   = "/usr/share/imu/bmi270_config.bin"
  CONFIG_SIZE   = 8192
  # The load address counts 16-bit words, so a chunk must be an even number of
  # bytes. The upper bound is the bus: on Modern every I2C transaction goes
  # through the display driver's service, which takes the length in a byte and
  # refuses anything past 255 -- and the register byte counts. 128 stays well
  # inside that on any path, at 64 transactions for the whole image.
  CHUNK_SIZE    = 128

  REG_CHIP_ID         = 0x00
  REG_ACC_X_LSB       = 0x0C
  REG_INTERNAL_STATUS = 0x21
  REG_TEMPERATURE     = 0x22
  REG_INIT_CTRL       = 0x59
  REG_INIT_ADDR_0     = 0x5B
  REG_INIT_DATA       = 0x5E
  REG_PWR_CONF        = 0x7C
  REG_PWR_CTRL        = 0x7D
  REG_CMD             = 0x7E
  REG_FIFO_LENGTH_0   = 0x24
  REG_FIFO_DATA       = 0x26
  REG_FIFO_CONFIG_1   = 0x49

  CMD_SOFT_RESET = 0xB6
  CMD_FIFO_FLUSH = 0xB0
  FIFO_ACC_ONLY  = 0x40   # FIFO_CONFIG_1: accelerometer frames, no headers
  FIFO_FRAME_BYTES = 6
  FIFO_READ_FRAMES = 40   # 240 bytes a transaction
  RESET_TRIES    = 20   # 2 ms apart, so up to 40 ms for the reset to finish
  PWR_CTRL_ON    = 0x0E   # temperature + accelerometer + gyroscope enabled
  INIT_OK        = 0x01   # low nibble of INTERNAL_STATUS after a good load

  # Full-scale defaults that a configuration load leaves behind.
  ACC_RANGE_G   = 8.0
  GYR_RANGE_DPS = 2000.0

  # Temperature register: 23 degC at zero, 1/512 degC per count.
  TEMP_OFFSET_C = 23.0
  TEMP_STEP_C   = 512.0

  attr_reader :address

  # Why the last init failed, as a short string, or nil. Every step that can
  # fail leaves its name here: a sensor that answers but will not start is
  # otherwise three indistinguishable failures behind one false.
  attr_reader :error

  # i2c:  an open I2C instance
  # addr: skip the probe and use this address (0x68 or 0x69)
  def initialize(i2c, addr = nil)
    @i2c = i2c
    @address = addr
    @ready = false
    @error = nil
  end

  def ready?
    @ready
  end

  # Look for the sensor and remember where it answered. Returns the address,
  # or nil when nothing on the bus identifies itself as a BMI270.
  def probe
    addrs = @address ? [@address] : DEFAULT_ADDRS
    addrs.each do |addr|
      begin
        data = @i2c.read(addr, 1, REG_CHIP_ID)
        if data && data.bytesize >= 1 && data.getbyte(0) == CHIP_ID
          @address = addr
          return addr
        end
      rescue
        # nothing at this address; try the next one
      end
    end
    nil
  end

  # Reset the sensor, upload the configuration image and start the
  # accelerometer and the gyroscope. Returns true once the sensor reports a
  # good load.
  def init(config_path = CONFIG_PATH)
    @ready = false
    @error = nil

    unless probe
      @error = "no sensor"
      return false
    end

    config = load_config(config_path)
    unless config
      @error = "config file"
      return false
    end

    write8(REG_CMD, CMD_SOFT_RESET)
    ::Machine.delay_ms(5)

    # A read after the reset is what keeps the interface in I2C mode, but the
    # part does not answer for the first few milliseconds and NACKs instead.
    # Ask until it does: one attempt is enough to fail on real hardware.
    awake = false
    tries = 0
    while tries < RESET_TRIES
      begin
        data = @i2c.read(@address, 1, REG_CHIP_ID)
        if data && data.bytesize >= 1 && data.getbyte(0) == CHIP_ID
          awake = true
          break
        end
      rescue
        # still in reset; try again below
      end
      ::Machine.delay_ms(2)
      tries += 1
    end
    unless awake
      @error = "no answer after reset"
      return false
    end

    write8(REG_PWR_CONF, 0x00)   # power saving off, otherwise the load fails
    ::Machine.delay_ms(1)
    write8(REG_INIT_CTRL, 0x00)  # start of the configuration load

    unless upload(config)
      @error = "config upload"
      return false
    end

    write8(REG_INIT_CTRL, 0x01)  # end of the configuration load

    # The sensor needs up to 20 ms to digest the image.
    ok = false
    tries = 0
    while tries < 20
      ::Machine.delay_ms(2)
      status = read8(REG_INTERNAL_STATUS)
      if status && (status & 0x0F) == INIT_OK
        ok = true
        break
      end
      tries += 1
    end
    unless ok
      @error = "load not accepted"
      return false
    end

    write8(REG_PWR_CTRL, PWR_CTRL_ON)
    ::Machine.delay_ms(2)
    @ready = true
    true
  end

  # Raw signed counts: {ax:, ay:, az:, gx:, gy:, gz:}
  def read_raw
    data = begin
      @i2c.read(@address, 12, REG_ACC_X_LSB)
    rescue
      nil
    end
    return nil unless data && data.bytesize >= 12

    {
      ax: s16(data, 0), ay: s16(data, 2), az: s16(data, 4),
      gx: s16(data, 6), gy: s16(data, 8), gz: s16(data, 10)
    }
  end

  # Acceleration in g: {x:, y:, z:}
  def read_accel
    raw = read_raw
    return nil unless raw
    res = ACC_RANGE_G / 32768.0
    { x: raw[:ax] * res, y: raw[:ay] * res, z: raw[:az] * res }
  end

  # Angular rate in degrees per second: {x:, y:, z:}
  def read_gyro
    raw = read_raw
    return nil unless raw
    res = GYR_RANGE_DPS / 32768.0
    { x: raw[:gx] * res, y: raw[:gy] * res, z: raw[:gz] * res }
  end

  # The FIFO, accelerometer frames only (6 bytes each, no headers): every
  # sample the sensor makes (100 Hz by default) is kept until read, so a
  # reader that polls late or unevenly still sees all of them. The FIFO
  # holds 2 KB (about 3 s of samples at 100 Hz); older frames are dropped
  # when it is full. Starts empty.
  def fifo_accel_start
    write8(REG_FIFO_CONFIG_1, FIFO_ACC_ONLY)
    write8(REG_CMD, CMD_FIFO_FLUSH)
  end

  # The accelerometer frames waiting in the FIFO, oldest first, as raw
  # signed counts in one flat Array [x, y, z, x, y, z, ...] (empty when
  # none; nil when the bus fails). At most max_frames are read; the rest
  # stay for the next call.
  def read_fifo_accel(max_frames = FIFO_READ_FRAMES)
    len_data = begin
      @i2c.read(@address, 2, REG_FIFO_LENGTH_0)
    rescue
      nil
    end
    return nil unless len_data && len_data.bytesize >= 2
    len = len_data.getbyte(0) | ((len_data.getbyte(1) & 0x3F) << 8)
    frames = len / FIFO_FRAME_BYTES
    frames = max_frames if frames > max_frames
    out = []
    while frames > 0
      # One transaction stays under the 255-byte limit of the bus service.
      n = frames > FIFO_READ_FRAMES ? FIFO_READ_FRAMES : frames
      data = begin
        @i2c.read(@address, n * FIFO_FRAME_BYTES, REG_FIFO_DATA)
      rescue
        nil
      end
      return nil unless data && data.bytesize >= n * FIFO_FRAME_BYTES
      i = 0
      while i < n
        o = i * FIFO_FRAME_BYTES
        x = s16(data, o)
        y = s16(data, o + 2)
        z = s16(data, o + 4)
        # 0x8000 on all three axes is the FIFO's "no data" frame.
        unless x == -32768 && y == -32768 && z == -32768
          out << x
          out << y
          out << z
        end
        i += 1
      end
      frames -= n
    end
    out
  end

  # Die temperature in degrees Celsius. Reads warm: it is the sensor, not the
  # room.
  def read_temperature
    data = begin
      @i2c.read(@address, 2, REG_TEMPERATURE)
    rescue
      nil
    end
    return nil unless data && data.bytesize >= 2
    TEMP_OFFSET_C + s16(data, 0) / TEMP_STEP_C
  end

  private def load_config(path)
    data = nil
    begin
      ::File.open(path, "r") { |f| data = f.read }
    rescue
      return nil
    end
    return nil unless data && data.bytesize == CONFIG_SIZE
    data
  end

  # Write the image in chunks. Before each chunk the load address is set in
  # 16-bit words: low nibble in 0x5B, the rest in 0x5C.
  private def upload(config)
    index = 0
    while index < CONFIG_SIZE
      words = index >> 1
      begin
        @i2c.write(@address, REG_INIT_ADDR_0, [words & 0x0F, words >> 4])
        @i2c.write(@address, REG_INIT_DATA, chunk_at(config, index))
      rescue
        return false
      end
      index += CHUNK_SIZE
    end
    true
  end

  # Byte-wise slicing: the strings are UTF-8 aware, so String#[] would count
  # characters instead of bytes on this data.
  private def chunk_at(config, index)
    bytes = []
    i = 0
    while i < CHUNK_SIZE && (index + i) < CONFIG_SIZE
      bytes << config.getbyte(index + i)
      i += 1
    end
    bytes
  end

  private def write8(reg, value)
    @i2c.write(@address, reg, value)
  end

  private def read8(reg)
    data = begin
      @i2c.read(@address, 1, reg)
    rescue
      nil
    end
    data && data.bytesize >= 1 ? data.getbyte(0) : nil
  end

  private def s16(data, offset)
    value = data.getbyte(offset) | (data.getbyte(offset + 1) << 8)
    value >= 0x8000 ? value - 0x10000 : value
  end
end
