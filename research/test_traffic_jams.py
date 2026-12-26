"""A change in population or in the commanded speed is not a moving vehicle."""
import unittest
from probe_traffic_jams import HORIZON, HZ, events, observe, outcome, validate, ref, REPORT


def car(key,s=0,model=20):
    return [key,model,1,s,20000,1,208,7,1,s,1,1,s,2000*key,0]


def incident(distance=12000):
    return [[t*HZ,int(t>0),0,[0,0,0],[car(1),car(2)]] for t in (0,1)]+[
            [(t+1)*HZ,1,0,[0,0,0],[car(1,distance),car(2,distance)]] for t in range(1,11)]


class JamTests(unittest.TestCase):
    def score(self,frames):
        episode,=observe(frames)
        return outcome(episode)

    def test_baseline(self):
        validate(ref.load(REPORT))

    def test_spacing(self):
        data=incident()
        data.pop(4)
        with self.assertRaises(ValueError):
            observe(data)

    def test_intervals(self):
        data=incident()
        for i in range(4,len(data)):
            data[i][1]+=min(i-3,3)
        self.assertEqual(list(events(data)),[(1,1),(4,6)])

    def test_no_contact(self):
        data=incident()
        for r in data:
            r[1]=0
        self.assertEqual(observe(data),[])

    def test_movement(self):
        self.assertTrue(self.score(incident())["verified"])
        self.assertFalse(self.score(incident(11999))["verified"])

    def test_window(self):
        data=incident(0)
        data[-1][-1]=[car(1,12000),car(2,12000)]
        score=self.score(data)
        self.assertEqual(score["changes"][0][-1],HORIZON)
        self.assertTrue(score["verified"])
        self.assertEqual(self.score(data[:-1])["changes"][0][1],"truncated")

    def test_no_substitution(self):
        data=incident()
        for r in data[2:]:
            r[-1][1]=car(3,18000)
        score=self.score(data)
        self.assertFalse(score["verified"])
        self.assertEqual(score["changes"][1][1],"lost")

    def test_still_present(self):
        data=incident(0)
        score=self.score(data)
        self.assertFalse(score["verified"])
        self.assertEqual(score["changes"][0][1],"stopped")

    def test_no_reentry(self):
        data=incident()
        data[4][-1].pop()
        with self.assertRaises(ValueError):
            self.score(data)

    def test_reused_id(self):
        data=incident()
        data[-1][-1][0][1]+=1
        with self.assertRaises(ValueError):
            self.score(data)

    def test_ignore_unrelated(self):
        data=incident()
        data[1][-1][1]=car(2,25000)
        self.assertFalse(self.score(data)["verified"])

    def test_contact_travel(self):
        data=incident()
        for f in data[2:]:
            f[1]=2
        self.assertFalse(self.score(data)["verified"])


if __name__=="__main__":
    unittest.main()
