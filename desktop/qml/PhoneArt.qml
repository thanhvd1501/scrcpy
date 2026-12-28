import QtQuick

// Decorative vector artwork, not a live preview of the device. No stream,
// screen capture, thumbnail download, animation, or texture from the phone.
Canvas {
    id: art
    property int variant: 0
    implicitWidth: 48
    implicitHeight: 76
    Accessible.ignored: true
    onVariantChanged: requestPaint()
    onPaint: {
        const g = getContext("2d")
        g.clearRect(0, 0, width, height)
        if (width <= 0 || height <= 0) return
        g.save()
        const s = Math.min(width / 57, height / 102)
        g.translate((width - 57*s)/2, (height - 102*s)/2)
        g.scale(s, s)
        const v = ((variant % 4) + 4) % 4
        function ramp(x,y,x2,y2,stops) {
            const z = g.createLinearGradient(x,y,x2,y2)
            for (let i=0; i<stops.length; ++i) z.addColorStop(stops[i][0],stops[i][1])
            return z
        }
        function round(x,y,w,h,r) {
            g.beginPath()
            g.moveTo(x+r,y); g.lineTo(x+w-r,y); g.quadraticCurveTo(x+w,y,x+w,y+r)
            g.lineTo(x+w,y+h-r); g.quadraticCurveTo(x+w,y+h,x+w-r,y+h)
            g.lineTo(x+r,y+h); g.quadraticCurveTo(x,y+h,x,y+h-r)
            g.lineTo(x,y+r); g.quadraticCurveTo(x,y,x+r,y); g.closePath()
        }
        function body(x,y,w,h,r,color) {round(x,y,w,h,r); g.fillStyle=color; g.fill()}
        function ribbon(y, a,b,c,d,e,f, stops) {
            g.beginPath(); g.moveTo(-4,y)
            g.bezierCurveTo(a,b,c,d,e,f); g.lineTo(60,105); g.lineTo(-4,105); g.closePath()
            g.fillStyle=ramp(7,y,52,100,stops); g.fill()
        }
        // Back edge, graphite side rail, bright chamfer, black bezel.
        body(7.4,3.5,44.2,96.8,6,"#d3dbe3")
        body(6.1,2.2,44.6,96.8,6,ramp(6,0,51,0,[[0,"#879199"],[.12,"#2d3339"],[.77,"#10181c"],[1,"#859198"]]))
        body(7.4,3.3,42.0,94.4,5,"#10191f")
        body(50.3,21,1.2,9,0.55,"#626d77")
        body(50.3,32,1.2,6,0.55,"#606c78")
        g.save()
        round(9,5.6,38.9,88.9,3.5); g.clip()
        if (v === 0) {
            g.fillStyle=ramp(1,3,52,92,[[0,"#07549e"],[.4,"#138fb9"],[.68,"#5cd092"],[1,"#eff186"]]); g.fillRect(8,5,42,91)
            ribbon(59,18,59,30,34,59,24,[[0,"#067b94"],[.54,"#1da994"],[1,"#aee84b"]])
            ribbon(72,25,63,30,43,57,42,[[0,"#a7d520"],[.6,"#d6e741"],[1,"#f4cc28"]])
            ribbon(90,19,73,27,78,59,53,[[0,"#e7aa05"],[.7,"#f0c926"],[1,"#f6e73e"]])
        } else if (v === 1) {
            g.fillStyle=ramp(8,4,47,86,[[0,"#9eb6e7"],[.45,"#dfd5df"],[1,"#fed2c3"]]); g.fillRect(8,5,42,91)
            ribbon(67,13,46,36,38,58,28,[[0,"#f1b498"],[.54,"#f9c8b3"],[1,"#d5c7de"]])
            ribbon(74,21,51,34,66,60,30,[[0,"#b7c9f3"],[.49,"#7da8e6"],[1,"#5078cd"]])
            ribbon(88,17,69,40,74,60,47,[[0,"#9dbfe7"],[.6,"#467fc9"],[1,"#224fab"]])
        } else if (v === 2) {
            g.fillStyle=ramp(8,5,45,90,[[0,"#132e42"],[.62,"#41647b"],[1,"#9bb6b4"]]); g.fillRect(8,5,42,91)
            // Small lunar disc and paper-cut teal mountain silhouettes.
            g.beginPath(); g.arc(35,30,10,0,Math.PI*2); g.fillStyle="#f5eed7"; g.fill()
            ribbon(70,18,65,31,32,59,43,[[0,"#8ba6a3"],[1,"#98ada6"]])
            ribbon(57,19,50,33,82,59,59,[[0,"#507c79"],[1,"#72928a"]])
            ribbon(86,17,70,34,70,59,58,[[0,"#244d53"],[1,"#52878a"]])
        } else {
            g.fillStyle=ramp(8,7,49,88,[[0,"#eac881"],[.45,"#fbecd1"],[1,"#eee2b5"]]); g.fillRect(8,5,42,91)
            ribbon(44,18,55,25,16,59,18,[[0,"#f1d993"],[1,"#c3994c"]])
            ribbon(72,9,28,34,55,57,39,[[0,"#c69c51"],[.45,"#ecce85"],[1,"#fcf1c4"]])
            ribbon(89,7,49,35,69,59,56,[[0,"#b3996a"],[.5,"#c9b37e"],[1,"#eadbb5"]])
        }
        g.restore()
        // Front-facing camera within the screen, no text or fake UI.
        g.beginPath(); g.arc(28.5,8.7,1.2,0,Math.PI*2); g.fillStyle="#29313f"; g.fill()
        g.restore()
    }
}
