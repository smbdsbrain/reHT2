import copy
import unittest
from unittest.mock import patch

from compare_company_save import COMPANY, digest, merge, verify_second

from compare_company import COST, FEE, PERIOD, check_work, ref, validate_result


class CompanyTests(unittest.TestCase):
    def setUp(self):
        self.result = ref.load(ref.EVIDENCE/"company-reht2.json")["results"]["steam"]

    def test_summary(self):
        validate_result(self.result)
        for key in ("exact","lost","solo","idle"):
            with self.subTest(key=key):
                bad = copy.deepcopy(self.result)
                bad["scenario"][key] = "hired"
                with self.assertRaises(ValueError):
                    validate_result(bad)

    def test_missing_slot(self):
        bad = copy.deepcopy(self.result)
        bad["catalog"]["verified_slots"].pop()
        with self.assertRaises(ValueError):
            validate_result(bad)

    def test_payment(self):
        card = self.result["scenario"]["hired"]
        for key in ("worker_micro","balance_micro","after_hire_micro","licences_after"):
            with self.subTest(key=key),self.assertRaises(ValueError):
                check_work(dict(card,**{key:card[key]+1}))
        for key in ("distance_mm","wages_micro","transaction_micro","renewals"):
            with self.subTest(key=key),self.assertRaises(ValueError):
                wrong = dict(card["work"])
                wrong[key] += 1
                check_work(dict(card,work=wrong))

    def resumed(self):
        first = self.result["scenario"]["hired"]
        summary = ref.load(ref.EVIDENCE/"company-save.json")
        company = summary["results"]["steam"]["result"]
        return first,dict(delivered=True,company=company,opening_micro=first["balance_micro"],
                          tick=company["tick"]-first["tick"]-company["work"]["ticks"],
                          transaction_micro=self.result["scenario"]["player_payment"])

    def test_resumed_accounts(self):
        first,r = self.resumed()
        verify_second(r,first)
        for key in ("first_expiry","licences_before","licences_after","tick","driver","worker_micro",
                    "fee_micro","candidate","used_mm","balance_micro","after_hire_micro"):
            with self.subTest(key=key),self.assertRaises(ValueError):
                bad = dict(r["company"],**{key:r["company"][key]+1})
                verify_second(dict(r,company=bad),first)

    def test_resumed_payment(self):
        first,r = self.resumed()
        for key in ("wages_micro","distance_mm","ticks","renewals","transaction_micro"):
            with self.subTest(key=key),self.assertRaises(ValueError):
                worker = dict(r["company"]["work"])
                worker[key] += 1
                verify_second(dict(r,company=dict(r["company"],work=worker)),first)

    def test_snapshot_exchange(self):
        evidence = ref.load(ref.EVIDENCE/"company-save.json")
        self.assertEqual(evidence["reference"],digest(COMPANY))
        reports = [dict(reference=evidence["reference"],platform=p,exchange=exchange,
                        source=src if exchange else None,program=evidence["programs"][p],
                        results=evidence["results"])
                   for p,src in evidence["read_from"].items() for exchange in (False,True)]
        with patch.object(ref,"load",side_effect=lambda r:r):
            self.assertEqual(merge(reports),evidence)
            for key,wrong in [("program","other"),("source",reports[-1]["platform"]),("results",{})]:
                with self.subTest(key=key),self.assertRaises(ValueError):
                    merge([*reports[:-1],dict(reports[-1],**{key:wrong})])

    def test_exact_distance(self):
        company = self.result["scenario"]["hired"]
        exact = dict(company["work"],distance_mm=PERIOD)
        with self.assertRaises(ValueError):
            check_work(dict(company,work=exact))
        self.assertEqual(company["worker_micro"],COST+FEE)


if __name__=="__main__":
    unittest.main()
