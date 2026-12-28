# The words of /app/test/arm_pilot.app.rb. What the arm says of itself (why it
# stopped or refused) comes in English and is shown as it is.
class ArmPilotApp
  WORDS = {
    "en" => {
      stop: "STOP", ready: "Ready posture", keep_a: "Keep A", keep_b: "Keep B", go_a: "Go to A", go_b: "Go to B",
      open: "Open", close: "Close", slow: "Slow", middle: "Mid", fast: "Fast", joints: "Joints", full: "Full",
      forward: "F", left: "L", height: "H", gripper: "open",
      steer: "steer", hand: "hand", desk: "desk", arm: "arm", motion: "motion", move: "move", grip: "gripper", plan: "plan",
      "A": "A", "B": "B",
      stopped: "stopped", moving: "moving", arrived: "arrived", planning: "planning", kept: "kept",
      not_kept: "nothing kept yet", no_motion: "motion.rb is not there", looking: "looking for an arm",
      power_off: "the servos have no power",
      waiting_wifi: "waiting for WiFi", connecting: "connecting", retrying: "not connected",
      help: ["Arrows: forward back left right", "R F: up, down  1 2 3: speed", "O C: open, close  H: ready",
             "A B: keep this place", "Shift+A, B: go there", "Space, S: STOP   Tab: next arm", "M: the hand / the joints",
             "Joints: up, down: which one", " left, right: 5 deg, Shift: 1", "Controller: left stick, right",
             " stick up, down; L1 R1: gripper", " triangle: ready, cross: STOP"]
    },
    "ja" => {
      stop: "停止", ready: "始めの姿勢", keep_a: "A 覚える", keep_b: "B 覚える", go_a: "A へ", go_b: "B へ",
      open: "開く", close: "閉じる", slow: "遅い", middle: "中", fast: "速い", joints: "関節", full: "全画面",
      forward: "前", left: "左", height: "高", gripper: "開き",
      steer: "操作", hand: "手先", desk: "机", arm: "アーム", motion: "motion", move: "移動", grip: "グリッパー", plan: "計画",
      "A": "A", "B": "B",
      stopped: "停止した", moving: "移動中", arrived: "着いた", planning: "計画中", kept: "覚えた",
      not_kept: "まだ覚えていない", no_motion: "motion.rb が無い", looking: "アームを探している",
      power_off: "サーボの電源が入っていない",
      waiting_wifi: "WiFi を待っている", connecting: "接続中", retrying: "つながっていない",
      help: ["矢印: 前後左右   R F: 上下", "1 2 3: 速さ   O C: 開く 閉じる", "H: 始めの姿勢", "A B: 今の場所を覚える",
             "Shift+A, B: そこへ動く", "Space, S: 停止   Tab: 次のアーム", "M: 手先と関節の切り替え",
             "関節: 上下で選ぶ", " 左右で 5 度、Shift で 1 度", "コントローラー: 左で前後左右", " 右で上下、L1 R1 で開閉",
             " 三角で始めの姿勢、バツで停止"]
    }
  }

  def add_words
    @words = WORDS[FmrbApp.language == "ja" ? "ja" : "en"]
  end

  def tr(key)
    @words[key.to_sym]
  end
end
