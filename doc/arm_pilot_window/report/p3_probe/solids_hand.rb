# ArmSolids with its marked methods (put_arm and paint; the others are called
# only from them) taken from hand-written C, where the firmware has it
# (hand_apply.rb). It is set up together with the FFT gem, when that is first
# named.
FftNative

class ArmSolidsChecked < ArmSolids
  include HandChecked
end

class ArmSolidsPacked < ArmSolids
  include HandPacked
end
